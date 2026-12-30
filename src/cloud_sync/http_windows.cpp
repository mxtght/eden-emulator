// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef NOMINMAX
#define NOMINMAX
#endif

#ifdef _WIN32

#include <algorithm>
#include <atomic>
#include <cctype>
#include <condition_variable>
#include <mutex>
#include <string>
#include <utility>

#include <windows.h>

#include <winhttp.h>

#include "cloud_sync/http.h"

namespace CloudSync {

namespace {

constexpr int ConnectTimeoutMs = 10000;
/// For one block. A slow connection needs time: giving up means starting the file again.
constexpr int SendTimeoutMs = 120000;
/// Longest silence accepted while receiving.
constexpr int IdleTimeoutMs = 30000;
/// Each block waits for the previous one: small ones made a distant service ten times slower.
constexpr std::size_t BufferSize = 512 * 1024;

std::wstring Widen(std::string_view text) {
    const int size = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(),
                                         static_cast<int>(text.size()), nullptr, 0);
    std::wstring wide(static_cast<std::size_t>(std::max(size, 0)), L'\0');
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), static_cast<int>(text.size()),
                        wide.data(), size);
    return wide;
}

std::string Narrow(std::wstring_view text) {
    const int size = WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()),
                                         nullptr, 0, nullptr, nullptr);
    std::string narrow(static_cast<std::size_t>(std::max(size, 0)), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), narrow.data(), size,
                        nullptr, nullptr);
    return narrow;
}

class Handle {
public:
    explicit Handle(HINTERNET handle_) : handle{handle_} {}
    ~Handle() {
        if (handle) {
            WinHttpCloseHandle(handle);
        }
    }
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;

    [[nodiscard]] HINTERNET Get() const {
        return handle;
    }

private:
    HINTERNET handle;
};

/// Requests are asynchronous only to be able to stop waiting for them.
class WinHttpTransport final : public HttpTransport {
public:
    WinHttpTransport()
        : session{WinHttpOpen(L"Eden-Cloud-Sync/1", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                              WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, WINHTTP_FLAG_ASYNC)} {
        if (session.Get()) {
            WinHttpSetTimeouts(session.Get(), ConnectTimeoutMs, ConnectTimeoutMs, SendTimeoutMs,
                               IdleTimeoutMs);
            DWORD protocols = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2;
            WinHttpSetOption(session.Get(), WINHTTP_OPTION_SECURE_PROTOCOLS, &protocols,
                             sizeof(protocols));
        }
    }

    std::optional<HttpResponse> Send(const HttpRequest& request) override;

    void Cancel() override {
        {
            std::scoped_lock lock{state.mutex};
            state.cancelled = true;
        }
        state.changed.notify_all();
    }

    void Resume() override {
        std::scoped_lock lock{state.mutex};
        state.cancelled = false;
    }

    bool IsCancelled() const override {
        std::scoped_lock lock{state.mutex};
        return state.cancelled;
    }

private:
    struct State {
        mutable std::mutex mutex;
        std::condition_variable changed;
        bool cancelled{};
        /// The pending operation ended.
        bool done{};
        bool failed{};
        bool closed{};
        DWORD transferred{};
    };

    static void CALLBACK OnStatus(HINTERNET, DWORD_PTR context, DWORD status, LPVOID information,
                                  DWORD length);

    /// Waits for the operation start launches. Returns false if it failed or was cancelled.
    template <typename F>
    bool Run(F&& start) {
        {
            std::scoped_lock lock{state.mutex};
            if (state.cancelled) {
                return false;
            }
            state.done = false;
            state.failed = false;
        }
        if (!start()) {
            return false;
        }
        std::unique_lock lock{state.mutex};
        state.changed.wait(lock, [this] { return state.done || state.cancelled; });
        return !state.cancelled && !state.failed;
    }

    std::optional<HttpResponse> Exchange(HINTERNET handle, const HttpRequest& request);

    State state;
    /// Outlives the request handle: a cancelled read may still write to it until the handle is
    /// closed.
    std::string buffer = std::string(BufferSize, '\0');
    Handle session;
    std::mutex send_mutex;
};

void CALLBACK WinHttpTransport::OnStatus(HINTERNET, DWORD_PTR context, DWORD status,
                                         LPVOID information, DWORD length) {
    if (context == 0) {
        return;
    }
    auto& state = *reinterpret_cast<State*>(context);
    // Notifies while holding the lock: the state may be gone right after the last one.
    std::scoped_lock lock{state.mutex};
    switch (status) {
    case WINHTTP_CALLBACK_STATUS_SENDREQUEST_COMPLETE:
    case WINHTTP_CALLBACK_STATUS_HEADERS_AVAILABLE:
        state.done = true;
        break;
    case WINHTTP_CALLBACK_STATUS_WRITE_COMPLETE:
        state.done = true;
        state.transferred = *static_cast<DWORD*>(information);
        break;
    case WINHTTP_CALLBACK_STATUS_READ_COMPLETE:
        state.done = true;
        state.transferred = length;
        break;
    case WINHTTP_CALLBACK_STATUS_REQUEST_ERROR:
        state.done = true;
        state.failed = true;
        break;
    case WINHTTP_CALLBACK_STATUS_HANDLE_CLOSING:
        state.closed = true;
        break;
    default:
        return;
    }
    state.changed.notify_all();
}

std::optional<HttpResponse> WinHttpTransport::Send(const HttpRequest& request) {
    std::scoped_lock send_lock{send_mutex};
    const auto url = Widen(request.url);
    URL_COMPONENTS parts{};
    parts.dwStructSize = sizeof(parts);
    parts.dwHostNameLength = 1;
    parts.dwUrlPathLength = 1;
    parts.dwExtraInfoLength = 1;
    if (!session.Get() || url.empty() ||
        !WinHttpCrackUrl(url.c_str(), static_cast<DWORD>(url.size()), 0, &parts)) {
        return std::nullopt;
    }
    const std::wstring host{parts.lpszHostName, parts.dwHostNameLength};
    std::wstring target{parts.lpszUrlPath, parts.dwUrlPathLength};
    target.append(parts.lpszExtraInfo, parts.dwExtraInfoLength);
    const bool secure = parts.nScheme == INTERNET_SCHEME_HTTPS;
    if (!secure && host != L"127.0.0.1") {
        // Nothing may leave this computer in clear.
        return std::nullopt;
    }
    const Handle connection{WinHttpConnect(session.Get(), host.c_str(), parts.nPort, 0)};
    if (!connection.Get()) {
        return std::nullopt;
    }
    // The address is already encoded: it must be sent as it is.
    HINTERNET handle =
        WinHttpOpenRequest(connection.Get(), Widen(request.method).c_str(), target.c_str(), nullptr,
                           WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                           WINHTTP_FLAG_ESCAPE_DISABLE | WINHTTP_FLAG_ESCAPE_DISABLE_QUERY |
                               (secure ? WINHTTP_FLAG_SECURE : 0));
    if (!handle) {
        return std::nullopt;
    }
    {
        std::scoped_lock lock{state.mutex};
        state.closed = false;
    }
    DWORD disabled =
        WINHTTP_DISABLE_REDIRECTS | WINHTTP_DISABLE_COOKIES | WINHTTP_DISABLE_AUTHENTICATION;
    DWORD_PTR context = reinterpret_cast<DWORD_PTR>(&state);
    const bool ready =
        WinHttpSetOption(handle, WINHTTP_OPTION_DISABLE_FEATURE, &disabled, sizeof(disabled)) &&
        WinHttpSetOption(handle, WINHTTP_OPTION_CONTEXT_VALUE, &context, sizeof(context)) &&
        WinHttpSetStatusCallback(handle, &OnStatus,
                                 WINHTTP_CALLBACK_FLAG_ALL_COMPLETIONS |
                                     WINHTTP_CALLBACK_FLAG_HANDLES,
                                 0) != WINHTTP_INVALID_STATUS_CALLBACK;
    auto response = ready ? Exchange(handle, request) : std::nullopt;
    WinHttpCloseHandle(handle);
    if (ready) {
        // Buffers of a cancelled operation are in use until then.
        std::unique_lock lock{state.mutex};
        state.changed.wait(lock, [this] { return state.closed; });
    }
    return response;
}

std::optional<HttpResponse> WinHttpTransport::Exchange(HINTERNET handle,
                                                       const HttpRequest& request) {
    std::wstring headers;
    for (const auto& [name, value] : request.headers) {
        if ((name + value).find_first_of("\r\n") != std::string::npos) {
            return std::nullopt;
        }
        headers += Widen(name + ": " + value + "\r\n");
    }
    if (request.body.size() > MAXDWORD) {
        return std::nullopt;
    }
    const auto body_size = static_cast<DWORD>(request.body.size());
    if (!Run([&] {
            return WinHttpSendRequest(
                handle, headers.empty() ? WINHTTP_NO_ADDITIONAL_HEADERS : headers.c_str(),
                static_cast<DWORD>(headers.size()), WINHTTP_NO_REQUEST_DATA, 0, body_size,
                reinterpret_cast<DWORD_PTR>(&state));
        })) {
        return std::nullopt;
    }
    for (std::size_t sent = 0; sent < request.body.size();) {
        const auto size = static_cast<DWORD>(std::min(BufferSize, request.body.size() - sent));
        if (!Run([&] {
                return WinHttpWriteData(handle, request.body.data() + sent, size, nullptr);
            })) {
            return std::nullopt;
        }
        std::scoped_lock lock{state.mutex};
        if (state.transferred == 0) {
            return std::nullopt;
        }
        sent += state.transferred;
    }
    if (!Run([&] { return WinHttpReceiveResponse(handle, nullptr); })) {
        return std::nullopt;
    }

    HttpResponse response;
    DWORD status{};
    DWORD size = sizeof(status);
    if (!WinHttpQueryHeaders(handle, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                             WINHTTP_HEADER_NAME_BY_INDEX, &status, &size,
                             WINHTTP_NO_HEADER_INDEX)) {
        return std::nullopt;
    }
    response.status = static_cast<int>(status);
    size = 0;
    WinHttpQueryHeaders(handle, WINHTTP_QUERY_RAW_HEADERS_CRLF, WINHTTP_HEADER_NAME_BY_INDEX,
                        nullptr, &size, WINHTTP_NO_HEADER_INDEX);
    std::wstring raw(size / sizeof(wchar_t), L'\0');
    if (size != 0 &&
        WinHttpQueryHeaders(handle, WINHTTP_QUERY_RAW_HEADERS_CRLF, WINHTTP_HEADER_NAME_BY_INDEX,
                            raw.data(), &size, WINHTTP_NO_HEADER_INDEX)) {
        auto text = Narrow(std::wstring_view{raw}.substr(0, size / sizeof(wchar_t)));
        for (std::size_t start = 0; start < text.size();) {
            const auto end = std::min(text.find("\r\n", start), text.size());
            const auto line = std::string_view{text}.substr(start, end - start);
            start = end + 2;
            const auto colon = line.find(':');
            if (colon == std::string_view::npos) {
                continue;
            }
            std::string name{line.substr(0, colon)};
            std::ranges::transform(name, name.begin(), [](unsigned char c) {
                return static_cast<char>(std::tolower(c));
            });
            const auto value = std::min(line.find_first_not_of(' ', colon + 1), line.size());
            response.headers.emplace_back(std::move(name), line.substr(value));
        }
    }

    while (true) {
        if (!Run([&] {
                return WinHttpReadData(handle, buffer.data(), static_cast<DWORD>(buffer.size()),
                                       nullptr);
            })) {
            return std::nullopt;
        }
        std::size_t received{};
        {
            std::scoped_lock lock{state.mutex};
            received = state.transferred;
        }
        if (received == 0) {
            break;
        }
        const auto kept =
            std::min<std::uint64_t>(received, request.max_response - response.body.size());
        response.body.append(buffer, 0, static_cast<std::size_t>(kept));
        if (kept < received) {
            response.too_large = true;
            return response;
        }
    }
    // A connection cut halfway must not look like a short answer.
    if (const auto length = response.Header("content-length");
        !length.empty() && request.method != "HEAD" &&
        length != std::to_string(response.body.size())) {
        return std::nullopt;
    }
    return response;
}

} // Anonymous namespace

std::unique_ptr<HttpTransport> CreateHttpTransport() {
    return std::make_unique<WinHttpTransport>();
}

} // namespace CloudSync

#else

#include "cloud_sync/http.h"

namespace CloudSync {

std::unique_ptr<HttpTransport> CreateHttpTransport() {
    return nullptr;
}

} // namespace CloudSync

#endif
