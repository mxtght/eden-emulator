// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <future>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "cloud_sync/backblaze.h"
#include "cloud_sync/cloud_folder.h"
#include "cloud_sync/cloud_transfer.h"
#include "cloud_sync/onedrive.h"
#include "tests/cloud_sync/fake_services.h"
#include "tests/cloud_sync/temporary_save.h"

using namespace CloudSync;
using CloudSync::Test::FakeBackblaze;
using CloudSync::Test::FakeOneDrive;
using CloudSync::Test::FakeService;
using CloudSync::Test::SaveKey;
using CloudSync::Test::TemporarySave;

namespace {

/// Both services, seen the way the rest of the program does.
struct Service {
    explicit Service(bool onedrive) {
        if (onedrive) {
            auto owned = std::make_unique<FakeOneDrive>();
            fake_onedrive = owned.get();
            fake = std::move(owned);
            account = std::make_shared<OneDriveAccount>(
                "r1", [this](const std::string& token) { saved_token = token; });
        } else {
            auto owned = std::make_unique<FakeBackblaze>();
            fake_backblaze = owned.get();
            fake = std::move(owned);
        }
        provider = Connect();
    }

    std::unique_ptr<CloudProvider> Connect() {
        if (fake_onedrive) {
            return std::make_unique<OneDriveProvider>(*fake, account, "id-Eden");
        }
        return std::make_unique<BackblazeProvider>(*fake, BackblazeKey{"key", "secret"},
                                                   "b1/mine/Eden/");
    }

    std::unique_ptr<CloudBrowser> Browse() {
        if (fake_onedrive) {
            return std::make_unique<OneDriveBrowser>(*fake, account);
        }
        return std::make_unique<BackblazeBrowser>(*fake, BackblazeKey{"key", "secret"});
    }

    void SetPageSize(std::size_t size) const {
        (fake_onedrive ? fake_onedrive->page_size : fake_backblaze->page_size) = size;
    }

    std::unique_ptr<FakeService> fake;
    FakeOneDrive* fake_onedrive{};
    FakeBackblaze* fake_backblaze{};
    std::shared_ptr<OneDriveAccount> account;
    std::string saved_token;
    std::unique_ptr<CloudProvider> provider;
};

} // Anonymous namespace

TEST_CASE("CloudSync: services remove one copy only", "[cloud_sync][cloud_perte]") {
    const bool onedrive = GENERATE(false, true);
    const bool encrypted = GENERATE(false, true);
    INFO("OneDrive: " << onedrive << ", encrypted: " << encrypted);
    Service service{onedrive};
    if (!onedrive) {
        service.fake_backblaze->capabilities += R"(,"deleteFiles")";
    }
    service.SetPageSize(2);
    std::optional<EncryptedProvider> wrapped;
    if (encrypted) {
        const auto keys = FolderKeys::Derive(std::string(32, 'k'));
        REQUIRE(keys);
        wrapped.emplace(*service.provider, *keys);
    }
    CloudProvider& cloud = encrypted ? *wrapped : *service.provider;
    std::string data;
    std::vector<CloudObject> before;
    REQUIRE(cloud.ListObjects("blobs", &before) == CloudStatus::Success);
    REQUIRE(before.empty());
    for (const std::string name : {"a", "b", "c", "d", "e"}) {
        REQUIRE(cloud.Put("blobs/" + name, name + name) == CloudStatus::Success);
    }
    REQUIRE(cloud.Put("saves/x/y", "0123456789") == CloudStatus::Success);
    REQUIRE(cloud.ListObjects("blobs", &before) == CloudStatus::Success);
    REQUIRE(before.size() == 5);
    std::ranges::sort(before, {}, &CloudObject::name);
    REQUIRE(before[0].name == "a");

    std::uint64_t usage{};
    std::uint64_t expected{};
    for (const auto& [name, stored] : service.fake->files) {
        expected += stored.size();
    }
    REQUIRE(cloud.MeasureUsage(&usage) == CloudStatus::Success);
    REQUIRE(usage == expected);

    REQUIRE(cloud.Remove(before[1]) == CloudStatus::Success);
    REQUIRE(cloud.Get("blobs/b", 100, &data) == CloudStatus::NotFound);
    // Another computer was faster.
    REQUIRE(cloud.Remove(before[1]) == CloudStatus::Success);

    SECTION("What was stored again stays") {
        REQUIRE(cloud.Renew("blobs/a", "aa") == CloudStatus::Success);
        REQUIRE(cloud.Remove(before[0]) == CloudStatus::Success);
        REQUIRE(cloud.Get("blobs/a", 100, &data) == CloudStatus::Success);
        REQUIRE(data == "aa");
    }
    SECTION("The others stay") {
        std::vector<CloudObject> after;
        REQUIRE(cloud.ListObjects("blobs", &after) == CloudStatus::Success);
        REQUIRE(after.size() == 4);
        REQUIRE(cloud.Get("saves/x/y", 100, &data) == CloudStatus::Success);
    }
    SECTION("A refusal is reported") {
        if (!onedrive) {
            service.fake_backblaze->capabilities = R"("listFiles","readFiles","writeFiles")";
            REQUIRE(cloud.Remove(before[2]) == CloudStatus::Rejected);
            REQUIRE(cloud.Get("blobs/c", 100, &data) == CloudStatus::Success);
        }
    }
}

TEST_CASE("CloudSync: services list several saves at once", "[cloud_sync][cloud_perte]") {
    const bool onedrive = GENERATE(false, true);
    const bool encrypted = GENERATE(false, true);
    INFO("OneDrive: " << onedrive << ", encrypted: " << encrypted);
    Service service{onedrive};
    service.SetPageSize(2);
    std::optional<EncryptedProvider> wrapped;
    if (encrypted) {
        const auto keys = FolderKeys::Derive(std::string(32, 'k'));
        REQUIRE(keys);
        wrapped.emplace(*service.provider, *keys);
    }
    CloudProvider& cloud = encrypted ? *wrapped : *service.provider;
    std::vector<std::vector<CloudObject>> found;
    std::size_t others = 9;
    REQUIRE(cloud.ListInside("saves", {"one"}, &found, &others) == CloudStatus::Success);
    REQUIRE(others == 0);
    REQUIRE(found.size() == 1);
    REQUIRE(found[0].empty());
    for (const std::string name : {"one/a", "one/b", "one/c", "two/d", "three/e"}) {
        REQUIRE(cloud.Put("saves/" + name, name) == CloudStatus::Success);
    }
    REQUIRE(cloud.Renew("saves/one/a", "one/a") == CloudStatus::Success);
    REQUIRE(cloud.Put("blobs/f", "f") == CloudStatus::Success);
    REQUIRE(cloud.ListInside("saves", {"two", "none", "one"}, &found, &others) ==
            CloudStatus::Success);
    REQUIRE(others == 1);
    REQUIRE(found.size() == 3);
    REQUIRE(found[0].size() == 1);
    REQUIRE(found[0][0].name == "d");
    REQUIRE(found[1].empty());
    std::vector<CloudObject> expected;
    REQUIRE(cloud.ListObjects("saves/one", &expected) == CloudStatus::Success);
    REQUIRE(found[2].size() == expected.size());
    for (std::size_t i = 0; i < expected.size(); ++i) {
        REQUIRE(found[2][i].name == expected[i].name);
        REQUIRE(found[2][i].copy == expected[i].copy);
        REQUIRE(found[2][i].size == expected[i].size);
    }
}

TEST_CASE("CloudSync: large files are stored again too", "[cloud_sync][cloud_perte]") {
    Service service{true};
    const std::string large(11 * 1024 * 1024, 'x');
    std::vector<CloudObject> before;
    REQUIRE(service.provider->Put("blobs/a", large) == CloudStatus::Success);
    REQUIRE(service.provider->ListObjects("blobs", &before) == CloudStatus::Success);
    REQUIRE(service.provider->Renew("blobs/a", large) == CloudStatus::Success);
    REQUIRE(service.provider->Remove(before.at(0)) == CloudStatus::Success);
    REQUIRE(service.fake->files.contains("Eden/blobs/a"));
}

TEST_CASE("CloudSync: services store and give back", "[cloud_sync][cloud_restauration]") {
    const bool onedrive = GENERATE(false, true);
    INFO("OneDrive: " << onedrive);
    Service service{onedrive};
    auto& cloud = *service.provider;
    std::vector<std::string> names;
    std::string data;
    REQUIRE(cloud.List("saves/x", &names) == CloudStatus::Success);
    REQUIRE(names.empty());
    REQUIRE(cloud.Get("blobs/a", 100, &data) == CloudStatus::NotFound);

    const std::string binary{"\0\xff\r\n%", 5};
    REQUIRE(cloud.Put("blobs/a", binary) == CloudStatus::Success);
    REQUIRE(cloud.Put("blobs/a", binary) == CloudStatus::Success);
    REQUIRE(cloud.Put("blobs/empty", "") == CloudStatus::Success);
    REQUIRE(cloud.Get("blobs/a", 5, &data) == CloudStatus::Success);
    REQUIRE(data == binary);
    REQUIRE(cloud.Get("blobs/a", 4, &data) == CloudStatus::NotFound);
    REQUIRE(cloud.Get("blobs/empty", 4, &data) == CloudStatus::Success);
    REQUIRE(data.empty());

    // More than one page, and only the direct children.
    service.SetPageSize(2);
    std::vector<std::string> expected;
    for (const std::string name : {"a", "b", "c", "d", "e"}) {
        REQUIRE(cloud.Put("saves/x/" + name, name) == CloudStatus::Success);
        expected.push_back(name);
    }
    REQUIRE(cloud.Put("saves/xy/z", "z") == CloudStatus::Success);
    REQUIRE(cloud.List("saves/x", &names) == CloudStatus::Success);
    REQUIRE(names == expected);

    SECTION("A large file") {
        std::string large(25 * 1024 * 1024 + 7, 'x');
        large[11 * 1024 * 1024] = 'y';
        REQUIRE(cloud.Put("blobs/large", large) == CloudStatus::Success);
        REQUIRE(cloud.Get("blobs/large", large.size(), &data) == CloudStatus::Success);
        REQUIRE(data == large);
        REQUIRE(cloud.Put("blobs/large", large) == CloudStatus::Success);
    }
    SECTION("Tokens expire") {
        ++service.fake->token;
        REQUIRE(cloud.Get("blobs/a", 5, &data) == CloudStatus::Success);
        ++service.fake->token;
        REQUIRE(cloud.Put("blobs/b", "b") == CloudStatus::Success);
        ++service.fake->token;
        REQUIRE(cloud.List("saves/x", &names) == CloudStatus::Success);
        REQUIRE(names == expected);
    }
}

TEST_CASE("CloudSync: a whole save goes through each service", "[cloud_sync][cloud_restauration]") {
    const bool onedrive = GENERATE(false, true);
    const bool encrypt = GENERATE(false, true);
    INFO("OneDrive: " << onedrive << ", encrypted: " << encrypt);
    Service service{onedrive};
    const auto password = encrypt ? std::optional<std::string>{"password"} : std::nullopt;
    FolderInfo info;
    REQUIRE(CreateFolder(*service.provider, password, &info, {.log2_n = 14}) ==
            FolderStatus::Success);

    TemporarySave first;
    first.Write("slot/é.bin", "progress");
    first.Write("zero.bin", "");
    Hash id;
    const auto connect = [&](CloudProvider& raw) -> std::unique_ptr<CloudProvider> {
        return std::make_unique<EncryptedProvider>(raw, *FolderKeys::Derive(*info.master_key));
    };
    {
        VersionStore store{first.StoreRoot(), info.id};
        id = first.Snapshot(store);
        const auto wrapped = encrypt ? connect(*service.provider) : nullptr;
        CloudTransfer transfer{store, wrapped ? *wrapped : *service.provider};
        REQUIRE(transfer.UploadPending(SaveKey).uploaded == 1);
    }
    TemporarySave second;
    const auto other = service.Connect();
    REQUIRE(OpenFolder(*other, password, &info) == FolderStatus::Success);
    const auto wrapped = encrypt ? connect(*other) : nullptr;
    VersionStore store{second.StoreRoot(), info.id};
    CloudTransfer transfer{store, wrapped ? *wrapped : *other};
    CloudTransfer::RemoteState remote;
    REQUIRE(transfer.FetchHistory(SaveKey, &remote) == CloudStatus::Success);
    REQUIRE(remote.heads == std::vector{id});
    REQUIRE(transfer.Download(SaveKey, id).local == Status::Success);
    Restorer restorer{store, second.Work()};
    REQUIRE(restorer.Restore({.save_key = std::string{SaveKey},
                              .version = id,
                              .save_directory = second.Save()}) == Status::Success);
    REQUIRE(second.Current() == first.Current());
}

TEST_CASE("CloudSync: service failures are told apart", "[cloud_sync][cloud_perte]") {
    const bool onedrive = GENERATE(false, true);
    INFO("OneDrive: " << onedrive);
    Service service{onedrive};
    auto& cloud = *service.provider;
    std::string data;
    std::vector<std::string> names;
    REQUIRE(cloud.Put("blobs/a", "a") == CloudStatus::Success);

    SECTION("Overloaded") {
        service.fake->next_answers = {HttpResponse{.status = 500}};
        REQUIRE(cloud.Get("blobs/a", 5, &data) == CloudStatus::Unavailable);
        service.fake->next_answers = {
            HttpResponse{.status = 503, .headers = {{"retry-after", "60"}}}};
        REQUIRE(cloud.List("saves/x", &names) == CloudStatus::Unavailable);
        // Left alone for as long as it asked.
        const auto count = service.fake->requests.size();
        REQUIRE(cloud.Get("blobs/a", 5, &data) == CloudStatus::Unavailable);
        REQUIRE(service.fake->requests.size() == count);
    }
    SECTION("Full, or not paid") {
        service.fake->next_answers = {HttpResponse{.status = onedrive ? 507 : 403}};
        REQUIRE(cloud.Put("blobs/b", "b") == CloudStatus::Rejected);
    }
    SECTION("Lost answers") {
        service.fake->lose_answers = true;
        REQUIRE(cloud.Put("blobs/b", "b") == CloudStatus::Unavailable);
        service.fake->lose_answers = false;
        REQUIRE(cloud.Put("blobs/b", "b") == CloudStatus::Success);
    }
    SECTION("Answers that make no sense") {
        for (const std::string body : {"", "<html>", "[]", "{}", R"({"files":[{}]})",
                                       R"({"value":[{}]})", R"({"files":5,"value":5})"}) {
            service.fake->next_answers = {HttpResponse{.status = 200, .body = body}};
            REQUIRE(cloud.List("saves/x", &names) == CloudStatus::Unavailable);
        }
    }
    SECTION("Something else was stored") {
        const auto wrong = onedrive ? R"({"size":999})" : R"({"contentSha1":"0"})";
        service.fake->next_answers = {HttpResponse{.status = 200, .body = wrong}};
        REQUIRE(cloud.Put("blobs/b", "b") == CloudStatus::Unavailable);
    }
    SECTION("Cancelled") {
        service.fake->Cancel();
        REQUIRE(cloud.Get("blobs/a", 5, &data) == CloudStatus::Unavailable);
    }
}

TEST_CASE("CloudSync: Backblaze refuses unusable keys", "[cloud_sync]") {
    FakeBackblaze fake;
    std::vector<CloudDirectory> found;
    SECTION("Wrong key") {
        BackblazeBrowser browser{fake, {"key", "wrong"}};
        REQUIRE(browser.ListDirectories("", &found) == CloudStatus::Rejected);
    }
    SECTION("Key that cannot write") {
        fake.capabilities = R"("listFiles","readFiles")";
        BackblazeBrowser browser{fake, {"key", "secret"}};
        REQUIRE(browser.ListDirectories("", &found) == CloudStatus::Rejected);
    }
    SECTION("Key restricted to a bucket") {
        fake.restricted_to = R"([{"id":"b1","name":"mine"}])";
        BackblazeBrowser browser{fake, {"key", "secret"}};
        REQUIRE(browser.ListDirectories("", &found) == CloudStatus::Success);
        REQUIRE(found.size() == 1);
        REQUIRE(found[0].id == "b1/mine/");
    }
    SECTION("Key restricted to a public bucket") {
        fake.restricted_to = R"([{"id":"b2","name":"open"}])";
        BackblazeBrowser browser{fake, {"key", "secret"}};
        REQUIRE(browser.ListDirectories("", &found) == CloudStatus::Success);
        REQUIRE(found.empty());
    }
    SECTION("Addresses that lead elsewhere") {
        for (const std::string url :
             {"http://api1.backblazeb2.com", "https://evil.example", "https://evilbackblazeb2.com",
              "https://evil.example#.backblazeb2.com", "https://a@127.0.0.1:.backblaze.com"}) {
            fake.next_answers = {HttpResponse{
                .status = 200,
                .body =
                    R"({"accountId":"a","authorizationToken":"t","apiInfo":{"storageApi":{)"
                    R"("downloadUrl":"https://f1.backblazeb2.com","apiUrl":")" +
                    url +
                    R"(","allowed":{"capabilities":["listFiles","readFiles","writeFiles"]}}}})"}};
            BackblazeBrowser browser{fake, {"key", "secret"}};
            REQUIRE(browser.ListDirectories("", &found) == CloudStatus::Unavailable);
            REQUIRE(fake.requests.back().url.starts_with("https://api.backblazeb2.com/"));
        }
    }
}

TEST_CASE("CloudSync: choosing a directory", "[cloud_sync]") {
    const bool onedrive = GENERATE(false, true);
    INFO("OneDrive: " << onedrive);
    Service service{onedrive};
    const auto browser = service.Browse();
    std::vector<CloudDirectory> found;
    REQUIRE(browser->ListDirectories("", &found) == CloudStatus::Success);
    REQUIRE(found.size() == 1);
    REQUIRE(found[0].name == (onedrive ? "Eden" : "mine"));
    CloudDirectory created;
    REQUIRE(browser->CreateDirectory(found[0].id, "My saves", &created) == CloudStatus::Success);
    REQUIRE(created.name == "My saves");
    CloudDirectory again;
    REQUIRE(browser->CreateDirectory(found[0].id, "My saves", &again) == CloudStatus::Success);
    REQUIRE(again.id == created.id);
    REQUIRE(browser->CreateDirectory(found[0].id, "a/b", &again) == CloudStatus::Rejected);

    std::unique_ptr<CloudProvider> provider;
    if (onedrive) {
        provider = std::make_unique<OneDriveProvider>(*service.fake, service.account, created.id);
    } else {
        provider = std::make_unique<BackblazeProvider>(*service.fake, BackblazeKey{"key", "secret"},
                                                       created.id);
    }
    FolderInfo info;
    REQUIRE(CreateFolder(*provider, std::nullopt, &info) == FolderStatus::Success);
    REQUIRE(browser->ListDirectories(found[0].id, &found) == CloudStatus::Success);
    REQUIRE(found.size() == 1);
    REQUIRE(found[0].id == created.id);
}

TEST_CASE("CloudSync: OneDrive tokens stay where they belong", "[cloud_sync]") {
    Service service{true};
    std::string data;
    REQUIRE(service.provider->Put("blobs/a", "a") == CloudStatus::Success);
    REQUIRE(service.saved_token == "r2");
    REQUIRE(service.provider->Get("blobs/a", 5, &data) == CloudStatus::Success);
    for (const auto& request : service.fake->requests) {
        const bool graph = request.url.starts_with("https://graph.microsoft.com/");
        const bool has_token = std::ranges::any_of(
            request.headers, [](const auto& header) { return header.first == "Authorization"; });
        REQUIRE(graph == has_token);
    }
    // A page of results cannot send the token elsewhere either.
    std::vector<std::string> names;
    service.fake->next_answers = {HttpResponse{
        .status = 200, .body = R"({"value":[],"@odata.nextLink":"https://evil.example/"})"}};
    REQUIRE(service.provider->List("blobs", &names) == CloudStatus::Rejected);
    REQUIRE(service.fake->requests.back().url.starts_with("https://graph.microsoft.com/"));

    SECTION("The user revoked the access") {
        service.fake_onedrive->refresh = 100;
        ++service.fake->token;
        REQUIRE(service.provider->Get("blobs/a", 5, &data) == CloudStatus::Rejected);
    }
    SECTION("The sign-in service is down") {
        ++service.fake->token;
        service.fake->next_answers = {std::nullopt, HttpResponse{.status = 503}};
        REQUIRE(service.provider->Get("blobs/a", 5, &data) == CloudStatus::Unavailable);
        REQUIRE(service.provider->Get("blobs/a", 5, &data) == CloudStatus::Success);
    }
    SECTION("The Eden folder was deleted online") {
        std::erase_if(service.fake_onedrive->folders,
                      [](const std::string& path) { return path.starts_with("Eden"); });
        service.fake->files.clear();
        // Not the same as an empty folder: the user must know.
        REQUIRE(service.provider->List("saves/x", &names) == CloudStatus::Rejected);
        REQUIRE(service.provider->Get("blobs/a", 5, &data) == CloudStatus::Rejected);
        REQUIRE(service.provider->Put("blobs/a", "a") == CloudStatus::Rejected);
    }
    SECTION("Only a subdirectory was deleted online") {
        std::erase(service.fake_onedrive->folders, "Eden/blobs");
        REQUIRE(service.provider->Put("blobs/b", "b") == CloudStatus::Unavailable);
        REQUIRE(service.provider->Put("blobs/b", "b") == CloudStatus::Success);
    }
}

TEST_CASE("CloudSync: signing in to OneDrive", "[cloud_sync]") {
    const auto login = BeginOneDriveLogin(1234);
    REQUIRE(login);
    REQUIRE(login->redirect_uri == "http://localhost:1234");
    REQUIRE(login->url.starts_with("https://login.microsoftonline.com/consumers/"));
    REQUIRE(login->url.find("redirect_uri=http%3A%2F%2Flocalhost%3A1234&") != std::string::npos);
    REQUIRE(login->url.find("code_challenge=" + ToBase64Url(*Sha256(login->verifier))) !=
            std::string::npos);
    REQUIRE(login->url.find(login->verifier) == std::string::npos);
    REQUIRE(BeginOneDriveLogin(1234)->state != login->state);

    const auto answer = "/?code=good%2Dcode&state=" + login->state;
    REQUIRE(ReadOneDriveAnswer(*login, answer) == "good-code");
    REQUIRE_FALSE(ReadOneDriveAnswer(*login, "/?code=good-code&state=other"));
    REQUIRE_FALSE(ReadOneDriveAnswer(*login, "/?code=good-code"));
    REQUIRE_FALSE(ReadOneDriveAnswer(*login, "/?error=access_denied&state=" + login->state));
    REQUIRE_FALSE(ReadOneDriveAnswer(*login, "/favicon.ico"));

    FakeOneDrive fake;
    std::string token;
    REQUIRE(FinishOneDriveLogin(fake, *login, "bad", &token) == CloudStatus::Rejected);
    REQUIRE(FinishOneDriveLogin(fake, *login, "good-code", &token) == CloudStatus::Success);
    REQUIRE(token == "r2");
    REQUIRE(fake.requests.back().body.find("code_verifier=" + login->verifier) !=
            std::string::npos);
}

TEST_CASE("CloudSync: a stuck sign-in does not hold who gives up", "[cloud_sync]") {
    /// The network stops answering in the middle of a request.
    class StuckTransport final : public HttpTransport {
    public:
        std::optional<HttpResponse> Send(const HttpRequest&) override {
            std::unique_lock lock{mutex};
            asked = true;
            changed.notify_all();
            changed.wait(lock, [this] { return cancelled; });
            return std::nullopt;
        }
        void Cancel() override {
            std::scoped_lock lock{mutex};
            cancelled = true;
            changed.notify_all();
        }
        void Resume() override {}
        bool IsCancelled() const override {
            std::scoped_lock lock{mutex};
            return cancelled;
        }
        void WaitUntilAsked() {
            std::unique_lock lock{mutex};
            changed.wait(lock, [this] { return asked; });
        }

    private:
        mutable std::mutex mutex;
        std::condition_variable changed;
        bool asked{};
        bool cancelled{};
    };
    OneDriveAccount account{"r1", {}};
    StuckTransport uploads;
    StuckTransport questions;
    auto upload = std::async(std::launch::async, [&] {
        std::string token;
        return account.GetToken(uploads, &token);
    });
    uploads.WaitUntilAsked();
    auto question = std::async(std::launch::async, [&] {
        std::string token;
        return account.GetToken(questions, &token);
    });
    questions.Cancel();
    const bool free = question.wait_for(std::chrono::seconds{5}) == std::future_status::ready;
    uploads.Cancel();
    REQUIRE(free);
    REQUIRE(question.get() == CloudStatus::Unavailable);
    REQUIRE(upload.get() == CloudStatus::Unavailable);
}
