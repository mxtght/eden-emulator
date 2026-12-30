// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "cloud_sync/cloud_provider.h"

namespace CloudSync::Test {

/// In-memory service whose failures are chosen by the test.
class FakeCloud final : public CloudProvider {
public:
    CloudStatus Put(std::string_view name, std::string_view data) override {
        std::scoped_lock lock{mutex};
        if (const auto failure = NextCall()) {
            // The answer got lost, although the service did store the object.
            if (answer_lost) {
                objects.emplace(name, data);
            }
            return *failure;
        }
        ++puts;
        order.emplace_back(name);
        objects.emplace(name, data);
        return CloudStatus::Success;
    }

    CloudStatus Get(std::string_view name, std::uint64_t max_size, std::string* out_data) override {
        std::scoped_lock lock{mutex};
        if (const auto failure = NextCall()) {
            return *failure;
        }
        const auto it = objects.find(name);
        if (it == objects.end() || it->second.size() > max_size) {
            return CloudStatus::NotFound;
        }
        *out_data = it->second;
        return CloudStatus::Success;
    }

    CloudStatus List(std::string_view directory, std::vector<std::string>* out_names) override {
        std::scoped_lock lock{mutex};
        if (const auto failure = NextCall()) {
            return *failure;
        }
        out_names->clear();
        for (const auto& [name, data] : objects) {
            if (name.starts_with(directory) &&
                name.find('/', directory.size()) == directory.size() &&
                name.find('/', directory.size() + 1) == std::string::npos) {
                out_names->push_back(name.substr(directory.size() + 1));
            }
        }
        return CloudStatus::Success;
    }

    std::mutex mutex;
    std::map<std::string, std::string, std::less<>> objects;
    std::vector<std::string> order;
    int puts{};
    /// Calls that succeed before the failures start. Negative: never fails.
    int calls_before_failure{-1};
    /// Only one call fails, then the service works again.
    bool fails_once{};
    CloudStatus failure_status{CloudStatus::Unavailable};
    bool answer_lost{};

private:
    std::optional<CloudStatus> NextCall() {
        if (calls_before_failure == 0) {
            if (fails_once) {
                calls_before_failure = -1;
            }
            return failure_status;
        }
        if (calls_before_failure > 0) {
            --calls_before_failure;
        }
        return std::nullopt;
    }
};

} // namespace CloudSync::Test
