// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "cloud_sync/platform.h"

#ifdef _WIN32

#include <chrono>
#include <format>

#include <winsock2.h>

#include <windows.h>

#include <dpapi.h>

namespace CloudSync {

namespace {

constexpr std::size_t MaxRequestSize = 16 * 1024;
constexpr auto ClientTimeout = std::chrono::seconds{5};

DATA_BLOB Blob(std::string_view data) {
    // Never written to, despite its type.
    return {static_cast<DWORD>(data.size()),
            reinterpret_cast<BYTE*>(const_cast<char*>(data.data()))};
}

std::string Take(DATA_BLOB& blob) {
    std::string data{reinterpret_cast<const char*>(blob.pbData), blob.cbData};
    SecureZeroMemory(blob.pbData, blob.cbData);
    LocalFree(blob.pbData);
    return data;
}

class WindowsFileLock final : public FileLock {
public:
    explicit WindowsFileLock(HANDLE handle_) : handle{handle_} {}
    ~WindowsFileLock() override {
        CloseHandle(handle);
    }

private:
    HANDLE handle;
};

class Socket {
public:
    explicit Socket(SOCKET socket_) : socket{socket_} {}
    ~Socket() {
        if (socket != INVALID_SOCKET) {
            closesocket(socket);
        }
    }
    Socket(const Socket&) = delete;
    Socket& operator=(const Socket&) = delete;

    [[nodiscard]] SOCKET Get() const {
        return socket;
    }

    /// Short waits, to notice quickly that the user gave up.
    [[nodiscard]] bool IsReadable() const {
        fd_set set;
        FD_ZERO(&set);
        FD_SET(socket, &set);
        const timeval timeout{.tv_sec = 0, .tv_usec = 100000};
        return select(0, &set, nullptr, nullptr, &timeout) > 0;
    }

private:
    SOCKET socket;
};

class WindowsLoginListener final : public LoginListener {
public:
    WindowsLoginListener() : started{WSAStartup(MAKEWORD(2, 2), &data) == 0} {
        listener = std::make_unique<Socket>(socket(AF_INET, SOCK_STREAM, IPPROTO_TCP));
        sockaddr_in address{};
        address.sin_family = AF_INET;
        address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        int size = sizeof(address);
        const BOOL exclusive = TRUE;
        if (setsockopt(listener->Get(), SOL_SOCKET, SO_EXCLUSIVEADDRUSE,
                       reinterpret_cast<const char*>(&exclusive), sizeof(exclusive)) == 0 &&
            bind(listener->Get(), reinterpret_cast<const sockaddr*>(&address), size) == 0 &&
            listen(listener->Get(), 8) == 0 &&
            getsockname(listener->Get(), reinterpret_cast<sockaddr*>(&address), &size) == 0) {
            port = ntohs(address.sin_port);
        }
    }

    ~WindowsLoginListener() override {
        listener.reset();
        if (started) {
            WSACleanup();
        }
    }

    std::uint16_t Port() const override {
        return port;
    }

    std::optional<std::string> Wait(std::stop_token stop, std::string_view message) override {
        while (!stop.stop_requested()) {
            if (!listener->IsReadable()) {
                continue;
            }
            const Socket client{accept(listener->Get(), nullptr, nullptr)};
            if (client.Get() == INVALID_SOCKET) {
                continue;
            }
            const auto request = ReadRequest(client, stop);
            const auto end = request.find(" HTTP/1.");
            if (!request.starts_with("GET /") || end == std::string::npos) {
                continue;
            }
            // The address holds a code: nothing may keep or forward it.
            const auto page = std::format(
                "<!DOCTYPE html><html><head><meta charset=\"utf-8\"><title>Eden</title></head>"
                "<body style=\"font-family:sans-serif;margin:3em\"><p>{}</p></body></html>",
                message);
            const auto answer = std::format(
                "HTTP/1.1 200 OK\r\nContent-Type: text/html; charset=utf-8\r\n"
                "Content-Length: {}\r\nCache-Control: no-store\r\nReferrer-Policy: no-referrer\r\n"
                "Content-Security-Policy: default-src 'none'; style-src 'unsafe-inline'\r\n"
                "Connection: close\r\n\r\n{}",
                page.size(), page);
            send(client.Get(), answer.data(), static_cast<int>(answer.size()), 0);
            shutdown(client.Get(), SD_SEND);
            return request.substr(4, end - 4);
        }
        return std::nullopt;
    }

private:
    static std::string ReadRequest(const Socket& client, const std::stop_token& stop) {
        std::string request;
        const auto end = std::chrono::steady_clock::now() + ClientTimeout;
        while (request.find("\r\n\r\n") == std::string::npos && request.size() < MaxRequestSize &&
               std::chrono::steady_clock::now() < end && !stop.stop_requested()) {
            if (!client.IsReadable()) {
                continue;
            }
            char buffer[2048];
            const int size = recv(client.Get(), buffer, sizeof(buffer), 0);
            if (size <= 0) {
                break;
            }
            request.append(buffer, static_cast<std::size_t>(size));
        }
        return request;
    }

    WSADATA data{};
    bool started;
    std::unique_ptr<Socket> listener;
    std::uint16_t port{};
};

} // Anonymous namespace

bool IsPlatformSupported() {
    return true;
}

std::optional<std::string> ProtectForUser(std::string_view data) {
    auto input = Blob(data);
    DATA_BLOB output{};
    if (!CryptProtectData(&input, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN,
                          &output)) {
        return std::nullopt;
    }
    return Take(output);
}

std::optional<std::string> UnprotectForUser(std::string_view data) {
    auto input = Blob(data);
    DATA_BLOB output{};
    if (!CryptUnprotectData(&input, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN,
                            &output)) {
        return std::nullopt;
    }
    return Take(output);
}

std::unique_ptr<FileLock> AcquireFileLock(const std::filesystem::path& path) {
    // The file itself stays open to others: an antivirus reading it is not another emulator.
    const HANDLE handle = CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE,
                                      FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                      nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (handle == INVALID_HANDLE_VALUE) {
        return nullptr;
    }
    auto lock = std::make_unique<WindowsFileLock>(handle);
    OVERLAPPED position{};
    if (!LockFileEx(handle, LOCKFILE_EXCLUSIVE_LOCK | LOCKFILE_FAIL_IMMEDIATELY, 0, 1, 0,
                    &position)) {
        return nullptr;
    }
    return lock;
}

std::unique_ptr<LoginListener> CreateLoginListener() {
    auto listener = std::make_unique<WindowsLoginListener>();
    return listener->Port() == 0 ? nullptr : std::move(listener);
}

} // namespace CloudSync

#else

namespace CloudSync {

bool IsPlatformSupported() {
    return false;
}

std::optional<std::string> ProtectForUser(std::string_view) {
    return std::nullopt;
}

std::optional<std::string> UnprotectForUser(std::string_view) {
    return std::nullopt;
}

std::unique_ptr<FileLock> AcquireFileLock(const std::filesystem::path&) {
    return nullptr;
}

std::unique_ptr<LoginListener> CreateLoginListener() {
    return nullptr;
}

} // namespace CloudSync

#endif
