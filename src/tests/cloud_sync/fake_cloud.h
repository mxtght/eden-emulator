// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <algorithm>
#include <cstdint>
#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <set>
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
        Store(name, data, false);
        return CloudStatus::Success;
    }

    CloudStatus Renew(std::string_view name, std::string_view data) override {
        std::scoped_lock lock{mutex};
        if (const auto failure = NextCall()) {
            return *failure;
        }
        ++puts;
        order.emplace_back(name);
        Store(name, data, true);
        return CloudStatus::Success;
    }

    CloudStatus ListObjects(std::string_view directory,
                            std::vector<CloudObject>* out_objects) override {
        std::vector<std::string> names;
        if (const auto status = List(directory, &names); status != CloudStatus::Success) {
            return status;
        }
        std::scoped_lock lock{mutex};
        out_objects->clear();
        for (const auto& name : names) {
            const auto full = std::string{directory} + '/' + name;
            const auto object = objects.find(full);
            if (object == objects.end()) {
                continue;
            }
            auto& numbers = copies[full];
            if (numbers.empty()) {
                numbers.push_back(++last_copy);
            }
            // The most recent one first.
            for (auto number = numbers.rbegin(); number != numbers.rend(); ++number) {
                out_objects->push_back(
                    {name, std::to_string(*number) + ' ' + full, object->second.size()});
            }
        }
        return CloudStatus::Success;
    }

    CloudStatus ListInside(std::string_view directory, const std::vector<std::string>& names,
                           std::vector<std::vector<CloudObject>>* out_objects,
                           std::size_t* out_others) override {
        std::set<std::string> others;
        {
            std::scoped_lock lock{mutex};
            if (const auto failure = NextCall()) {
                return *failure;
            }
            const auto prefix = std::string{directory} + '/';
            for (const auto& [name, data] : objects) {
                const auto end = name.find('/', prefix.size());
                if (name.starts_with(prefix) && end != std::string::npos) {
                    others.insert(name.substr(prefix.size(), end - prefix.size()));
                }
            }
        }
        out_objects->assign(names.size(), {});
        for (std::size_t i = 0; i < names.size(); ++i) {
            if (others.erase(names[i]) != 0) {
                const auto status =
                    ListObjects(std::string{directory} + '/' + names[i], &(*out_objects)[i]);
                if (status != CloudStatus::Success) {
                    return status;
                }
            }
        }
        *out_others = others.size();
        return CloudStatus::Success;
    }

    CloudStatus Remove(const CloudObject& object) override {
        if (before_remove) {
            before_remove();
        }
        std::scoped_lock lock{mutex};
        if (const auto failure = NextCall()) {
            return *failure;
        }
        const auto separator = object.copy.find(' ');
        const auto name = object.copy.substr(separator + 1);
        auto& numbers = copies[name];
        if (std::erase(numbers, std::stoull(object.copy.substr(0, separator))) != 0) {
            removed.push_back(name);
            if (numbers.empty()) {
                objects.erase(name);
            }
        }
        return CloudStatus::Success;
    }

    CloudStatus MeasureUsage(std::uint64_t* out_size) override {
        std::scoped_lock lock{mutex};
        if (const auto failure = NextCall()) {
            return *failure;
        }
        *out_size = 0;
        for (const auto& [name, data] : objects) {
            const auto it = copies.find(name);
            *out_size += data.size() *
                         (it == copies.end() ? 1 : std::max<std::size_t>(it->second.size(), 1));
        }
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
    /// Whether storing a name again keeps the older copies, as Backblaze does.
    bool keeps_copies{true};
    std::vector<std::string> removed;
    std::function<void()> before_remove;

private:
    void Store(std::string_view name, std::string_view data, bool renew) {
        auto& numbers = copies[std::string{name}];
        const bool present = objects.contains(name);
        if (!present) {
            numbers.clear();
        } else if (numbers.empty()) {
            numbers.push_back(++last_copy);
        }
        objects.emplace(name, data);
        if (present && !keeps_copies) {
            if (!renew) {
                return;
            }
            numbers.clear();
        }
        numbers.push_back(++last_copy);
    }

    std::map<std::string, std::vector<std::uint64_t>, std::less<>> copies;
    std::uint64_t last_copy{};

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

/// Passes every call on. Tests override those they are about.
class WrappedCloud : public CloudProvider {
public:
    explicit WrappedCloud(CloudProvider& cloud_) : cloud{cloud_} {}
    CloudStatus Put(std::string_view name, std::string_view data) override {
        return cloud.Put(name, data);
    }
    CloudStatus Get(std::string_view name, std::uint64_t max_size, std::string* out) override {
        return cloud.Get(name, max_size, out);
    }
    CloudStatus List(std::string_view directory, std::vector<std::string>* out) override {
        return cloud.List(directory, out);
    }
    CloudStatus Renew(std::string_view name, std::string_view data) override {
        // One place to override. FakeCloud makes a new copy each time by default.
        return Put(name, data);
    }
    CloudStatus ListObjects(std::string_view directory, std::vector<CloudObject>* out) override {
        return cloud.ListObjects(directory, out);
    }
    CloudStatus ListInside(std::string_view directory, const std::vector<std::string>& names,
                           std::vector<std::vector<CloudObject>>* out_objects,
                           std::size_t* out_others) override {
        return cloud.ListInside(directory, names, out_objects, out_others);
    }
    CloudStatus Remove(const CloudObject& object) override {
        return cloud.Remove(object);
    }
    CloudStatus MeasureUsage(std::uint64_t* out_size) override {
        return cloud.MeasureUsage(out_size);
    }
    std::chrono::milliseconds MeasureDelay() const override {
        return cloud.MeasureDelay();
    }

protected:
    CloudProvider& cloud;
};

} // namespace CloudSync::Test
