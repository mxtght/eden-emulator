// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef NOMINMAX
#define NOMINMAX
#endif

#ifdef _WIN32

#include <chrono>
#include <filesystem>
#include <functional>
#include <future>
#include <optional>
#include <stop_token>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <winsock2.h>

#include <windows.h>

#include <catch2/catch_test_macros.hpp>

#include "cloud_sync/file_util.h"
#include "cloud_sync/http.h"
#include "cloud_sync/platform.h"
#include "cloud_sync/restorer.h"
#include "cloud_sync/sync_manager.h"
#include "tests/cloud_sync/fake_cloud.h"
#include "tests/cloud_sync/temporary_save.h"

using namespace CloudSync;
using namespace std::chrono_literals;

namespace {

/// Accepts one connection on this computer, sends raw bytes, then closes.
class RawServer {
public:
    explicit RawServer(std::string answer, bool silent = false) {
        WSADATA data;
        REQUIRE(WSAStartup(MAKEWORD(2, 2), &data) == 0);
        listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        sockaddr_in address{};
        address.sin_family = AF_INET;
        address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        int size = sizeof(address);
        REQUIRE(bind(listener, reinterpret_cast<const sockaddr*>(&address), size) == 0);
        REQUIRE(listen(listener, 1) == 0);
        REQUIRE(getsockname(listener, reinterpret_cast<sockaddr*>(&address), &size) == 0);
        url = "http://127.0.0.1:" + std::to_string(ntohs(address.sin_port)) + "/a%20b?x=%2F";
        thread = std::thread{[this, answer = std::move(answer), silent] {
            const SOCKET client = accept(listener, nullptr, nullptr);
            char buffer[65536];
            while (true) {
                const auto header = request.find("\r\n\r\n");
                const auto length = request.find("Content-Length: ");
                const std::size_t body =
                    length == std::string::npos ? 0 : std::stoul(request.substr(length + 16));
                if (header != std::string::npos && request.size() >= header + 4 + body) {
                    break;
                }
                const int received = recv(client, buffer, sizeof(buffer), 0);
                if (received <= 0) {
                    break;
                }
                request.append(buffer, static_cast<std::size_t>(received));
            }
            if (silent) {
                // Until the other side gives up.
                static_cast<void>(recv(client, buffer, sizeof(buffer), 0));
            } else {
                send(client, answer.data(), static_cast<int>(answer.size()), 0);
            }
            shutdown(client, SD_SEND);
            static_cast<void>(recv(client, buffer, sizeof(buffer), 0));
            closesocket(client);
        }};
    }

    ~RawServer() {
        thread.join();
        closesocket(listener);
        WSACleanup();
    }

    std::string url;
    std::string request;

private:
    SOCKET listener;
    std::thread thread;
};

} // Anonymous namespace

TEST_CASE("CloudSync: requests are sent as they are", "[cloud_sync]") {
    const auto transport = CreateHttpTransport();
    REQUIRE(transport);
    const std::string body(300000, 'b');
    std::optional<HttpResponse> response;
    std::string received;
    {
        RawServer server{"HTTP/1.1 302 Found\r\nLocation: http://127.0.0.1:1/\r\nX-Test: a: b\r\n"
                         "Content-Length: 5\r\n\r\nhello"};
        response = transport->Send(
            {.method = "PUT", .url = server.url, .headers = {{"X-Name", "value"}}, .body = body});
        REQUIRE(response);
        received = server.request;
    }
    // Not followed.
    REQUIRE(response->status == 302);
    REQUIRE(response->Header("location") == "http://127.0.0.1:1/");
    REQUIRE(response->Header("x-test") == "a: b");
    REQUIRE(response->body == "hello");
    REQUIRE(received.starts_with("PUT /a%20b?x=%2F HTTP/1.1\r\n"));
    REQUIRE(received.find("\r\nX-Name: value\r\n") != std::string::npos);
    REQUIRE(received.ends_with(body));

    REQUIRE_FALSE(transport->Send({.method = "GET", .url = "http://example.com/"}));
    REQUIRE_FALSE(transport->Send(
        {.method = "GET", .url = "http://127.0.0.1:1/", .headers = {{"A", "b\r\nC: d"}}}));
}

TEST_CASE("CloudSync: incomplete and oversized answers are noticed", "[cloud_sync][cloud_perte]") {
    const auto transport = CreateHttpTransport();
    SECTION("Cut halfway") {
        RawServer server{"HTTP/1.1 200 OK\r\nContent-Length: 10\r\n\r\nhello"};
        REQUIRE_FALSE(transport->Send({.method = "GET", .url = server.url}));
    }
    SECTION("Cut halfway, in chunks") {
        RawServer server{
            "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nhello\r\n5\r\nwo"};
        REQUIRE_FALSE(transport->Send({.method = "GET", .url = server.url}));
    }
    SECTION("Not HTTP") {
        RawServer server{"nonsense\r\n\r\n"};
        REQUIRE_FALSE(transport->Send({.method = "GET", .url = server.url}));
    }
    SECTION("Too large") {
        RawServer server{"HTTP/1.1 200 OK\r\nContent-Length: 10\r\n\r\n0123456789"};
        const auto response =
            transport->Send({.method = "GET", .url = server.url, .max_response = 9});
        REQUIRE(response);
        REQUIRE(response->too_large);
        REQUIRE(response->body == "012345678");
    }
    SECTION("Exactly as large as allowed") {
        RawServer server{"HTTP/1.1 200 OK\r\nContent-Length: 10\r\n\r\n0123456789"};
        const auto response =
            transport->Send({.method = "GET", .url = server.url, .max_response = 10});
        REQUIRE(response);
        REQUIRE_FALSE(response->too_large);
    }
}

TEST_CASE("CloudSync: a silent server can be given up on at once", "[cloud_sync]") {
    const auto transport = CreateHttpTransport();
    RawServer server{"", true};
    auto pending = std::async(
        std::launch::async, [&] { return transport->Send({.method = "GET", .url = server.url}); });
    REQUIRE(pending.wait_for(200ms) == std::future_status::timeout);
    transport->Cancel();
    REQUIRE(pending.wait_for(5s) == std::future_status::ready);
    REQUIRE_FALSE(pending.get());
    REQUIRE_FALSE(transport->Send({.method = "GET", .url = server.url}));
}

TEST_CASE("CloudSync: the browser comes back after signing in", "[cloud_sync]") {
    const auto listener = CreateLoginListener();
    REQUIRE(listener);
    const auto transport = CreateHttpTransport();
    auto target = std::async(std::launch::async,
                             [&] { return listener->Wait(std::stop_token{}, "Terminé"); });
    const auto response = transport->Send(
        {.method = "GET",
         .url = "http://127.0.0.1:" + std::to_string(listener->Port()) + "/?code=1&state=2"});
    REQUIRE(target.get() == "/?code=1&state=2");
    REQUIRE(response);
    REQUIRE(response->body.find("Terminé") != std::string::npos);

    std::stop_source stop;
    auto stopped =
        std::async(std::launch::async, [&] { return listener->Wait(stop.get_token(), ""); });
    stop.request_stop();
    REQUIRE(stopped.wait_for(5s) == std::future_status::ready);
    REQUIRE_FALSE(stopped.get());
}

TEST_CASE("CloudSync: a scanner reading the lock is not another emulator", "[cloud_sync]") {
    CloudSync::Test::TemporarySave computer;
    const auto path = computer.root / "lock";
    {
        REQUIRE(AcquireFileLock(path));
    }
    const HANDLE scanner = CreateFileW(path.c_str(), GENERIC_READ,
                                       FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                       nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    REQUIRE(scanner != INVALID_HANDLE_VALUE);
    auto lock = AcquireFileLock(path);
    CHECK(lock);
    CHECK_FALSE(AcquireFileLock(path));
    lock.reset();
    CHECK(AcquireFileLock(path));
    CloseHandle(scanner);
}

TEST_CASE("CloudSync: a scanner holding a file only delays its replacement", "[cloud_sync]") {
    CloudSync::Test::TemporarySave computer;
    const auto path = computer.root / "file";
    REQUIRE(WriteFileAtomic(path, "old") == Status::Success);
    // Without FILE_SHARE_DELETE, the file cannot be replaced.
    const HANDLE scanner = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                                       OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    REQUIRE(scanner != INVALID_HANDLE_VALUE);
    std::jthread release{[scanner] {
        std::this_thread::sleep_for(100ms);
        CloseHandle(scanner);
    }};
    REQUIRE(WriteFileAtomic(path, "new") == Status::Success);
    REQUIRE(CloudSync::Test::TemporarySave::ReadFrom(path) == "new");
}

TEST_CASE("CloudSync: credentials are unreadable on the disk", "[cloud_sync]") {
    const auto hidden = ProtectForUser("a test value");
    REQUIRE(hidden);
    REQUIRE(hidden->find("test") == std::string::npos);
    REQUIRE(UnprotectForUser(*hidden) == "a test value");
    REQUIRE_FALSE(UnprotectForUser("not protected"));
}

TEST_CASE("CloudSync: a cancelled restore whose journal is in use", "[cloud_sync][cloud_perte]") {
    Test::TemporarySave save;
    save.Write("a.bin", "one");
    VersionStore store{save.StoreRoot(), "cloud"};
    const auto first = save.Snapshot(store);
    save.Write("a.bin", "two");
    const auto second = save.Snapshot(store);
    Restorer restorer{store, save.Work()};
    HANDLE journal = INVALID_HANDLE_VALUE;
    restorer.before_step = [&](int step) {
        if (step == 2) {
            save.Write("a.bin", "three");
            for (const auto& entry :
                 std::filesystem::directory_iterator{save.Work() / Test::SaveKey}) {
                if (entry.is_regular_file()) {
                    journal = CreateFileW(entry.path().c_str(), GENERIC_READ, 0, nullptr,
                                          OPEN_EXISTING, 0, nullptr);
                }
            }
        }
        return true;
    };
    const auto status = restorer.Restore(
        {.save_key = std::string{Test::SaveKey}, .version = first, .save_directory = save.Save()});
    REQUIRE(journal != INVALID_HANDLE_VALUE);
    CloseHandle(journal);
    REQUIRE(status == Status::ChangedDuringCopy);
    // The next start must not believe that the first version was put in place.
    REQUIRE(restorer.Recover().empty());
    std::optional<Hash> head;
    REQUIRE(store.GetHead(Test::SaveKey, save.Save(), &head) == Status::Success);
    REQUIRE(head == second);
    REQUIRE(save.Read("a.bin") == "three");
}

TEST_CASE("CloudSync: a file held for an instant by an antivirus", "[cloud_sync][cloud_perte]") {
    /// Nobody else can open the file, for some time.
    const auto hold = [](const std::filesystem::path& path, std::chrono::milliseconds duration) {
        const HANDLE file =
            CreateFileW(path.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
        REQUIRE(file != INVALID_HANDLE_VALUE);
        return std::async(std::launch::async, [file, duration] {
            std::this_thread::sleep_for(duration);
            CloseHandle(file);
        });
    };
    /// Holds a file while a version is sent.
    struct HoldingCloud final : CloudProvider {
        CloudStatus Put(std::string_view name, std::string_view data) override {
            if (on_version && name.starts_with("saves/")) {
                std::exchange(on_version, nullptr)();
            }
            return cloud.Put(name, data);
        }
        CloudStatus Get(std::string_view name, std::uint64_t max_size, std::string* data) override {
            return cloud.Get(name, max_size, data);
        }
        CloudStatus List(std::string_view directory, std::vector<std::string>* names) override {
            return cloud.List(directory, names);
        }
        Test::FakeCloud cloud;
        std::function<void()> on_version;
    } cloud;
    const std::string key = "device-0100000000001000";
    Test::TemporarySave save;
    const SyncOptions options{.root = save.root / "sync",
                              .work_root = save.root / "work",
                              .device = "pc1",
                              .cloud_folder = "cloud",
                              .idle_delay = 1h,
                              .first_retry = 10ms,
                              .last_retry = 50ms};
    std::future<void> held;
    SyncManager manager{options, cloud, cloud};
    save.Write("a.bin", "one");
    REQUIRE(manager.RecordSave(key, save.Save()) == Status::Success);
    REQUIRE(manager.WaitForUploads(10s));
    const VersionStore store{options.root / "store", options.cloud_folder};
    const auto first = store.ListVersions(key).at(0);
    const auto receipt = options.root / "store" / "saves" / key / "sent" / "cloud" / first;

    SECTION("Its receipt still counts") {
        held = hold(receipt, 20ms);
        REQUIRE(store.HasReceipt(key, first));
    }
    SECTION("A file that did not change does not prevent recording the others") {
        const auto digest = store.LoadVersion(key, first)->contents.files.at(0).digest.hash;
        held = hold(options.root / "store" / "blobs" / digest.substr(0, 2) / digest, 2s);
        save.Write("b.bin", "two");
        REQUIRE(manager.RecordSave(key, save.Save()) == Status::Success);
        held.get();
        REQUIRE(manager.WaitForUploads(10s));
        REQUIRE(store.ListVersions(key).size() == 2);
    }
    SECTION("It no longer counts once the cloud lost something") {
        const auto lost =
            "blobs/" + store.LoadVersion(key, first)->contents.files.at(0).digest.hash;
        save.Write("b.bin", "two");
        REQUIRE(manager.RecordSave(key, save.Save()) == Status::Success);
        REQUIRE(manager.WaitForUploads(10s));
        // The most recent version and a file it shares with the first one.
        {
            std::scoped_lock lock{cloud.cloud.mutex};
            for (const auto& id : store.ListVersions(key)) {
                if (id != first) {
                    REQUIRE(cloud.cloud.objects.erase("saves/" + key + "/" + id) == 1);
                }
            }
            REQUIRE(cloud.cloud.objects.erase(lost) == 1);
        }
        held = hold(receipt, 1s);
        REQUIRE(manager.PrepareLaunch(key, save.Save()).action == LaunchAction::Play);
        REQUIRE(manager.WaitForUploads(10s));
        held.get();
        REQUIRE(manager.WaitForUploads(10s));
        std::scoped_lock lock{cloud.cloud.mutex};
        REQUIRE(cloud.cloud.objects.contains(lost));
    }
    SECTION("Uploads do not stop there") {
        cloud.on_version = [&] { held = hold(receipt, 300ms); };
        save.Write("a.bin", "two");
        REQUIRE(manager.RecordSave(key, save.Save()) == Status::Success);
        REQUIRE(manager.WaitForUploads(10s));
        REQUIRE(manager.GetState().pending == 0);
    }
}

#endif
