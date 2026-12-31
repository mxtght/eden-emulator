// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <format>
#include <functional>
#include <limits>
#include <optional>
#include <string_view>
#include <utility>
#include <vector>

#include "cloud_sync/file_util.h"
#include "cloud_sync/shared_limits.h"

namespace CloudSync {

namespace {

constexpr std::uint64_t MaxLimitsSize = 4096;

} // Anonymous namespace

SharedLimits::SharedLimits(std::filesystem::path file_, std::string cloud_folder_,
                           std::string device_)
    : file{std::move(file_)}, cloud_folder{std::move(cloud_folder_)}, device{std::move(device_)} {
    Load();
}

void SharedLimits::Load() {
    // The folder, the name of the object, then the same text as in the cloud.
    const auto text = ReadSmallFile(file, MaxLimitsSize);
    if (!text) {
        return;
    }
    const auto first = text->find('\n');
    const auto second = first == std::string::npos ? first : text->find('\n', first + 1);
    if (second == std::string::npos || text->substr(0, first) != cloud_folder) {
        return;
    }
    if (const auto limits = ParseLimits(std::string_view{*text}.substr(second + 1))) {
        name = text->substr(first + 1, second - first - 1);
        state = {.limits = *limits, .defined = true, .known = true};
    }
}

Status SharedLimits::Save(const Stored& stored) {
    const auto status = WriteFileAtomic(
        file, std::format("{}\n{}\n{}", cloud_folder, stored.name, Serialize(stored.limits)));
    if (status == Status::Success) {
        name = stored.name;
        state = {.limits = stored.limits, .defined = true, .known = true};
    }
    return status;
}

SharedLimitsState SharedLimits::Get() const {
    std::scoped_lock lock{mutex};
    return state;
}

Status SharedLimits::Set(const Limits& limits) {
    if (!ParseLimits(Serialize(limits))) {
        return Status::Corrupted;
    }
    std::scoped_lock lock{mutex};
    const auto status = Save({.name = {}, .limits = limits});
    if (status == Status::Success) {
        ++changes;
    }
    return status;
}

bool SharedLimits::HasUnsent() const {
    std::scoped_lock lock{mutex};
    return state.defined && name.empty();
}

CloudStatus SharedLimits::Synchronize(CloudProvider& provider) {
    std::vector<std::string> names;
    if (const auto status = provider.List("settings", &names); status != CloudStatus::Success) {
        return status;
    }
    std::erase_if(names, [](const std::string& entry) { return !ReadLimitsName(entry); });
    // The highest number first. The same one twice comes from two changes at the same time: every
    // computer must pick the same.
    std::ranges::sort(names, std::greater{});

    std::unique_lock lock{mutex};
    const bool lost = state.defined && names.empty();
    if (state.defined && (name.empty() || lost)) {
        const auto highest = names.empty() ? 0 : *ReadLimitsName(names.front());
        if (highest == std::numeric_limits<std::uint32_t>::max()) {
            return CloudStatus::Rejected;
        }
        const Stored sent{.name = LimitsName(highest + 1, device), .limits = state.limits};
        const auto before = changes;
        lock.unlock();
        const auto status =
            provider.Put(std::format("settings/{}", sent.name), Serialize(sent.limits));
        lock.lock();
        if (status == CloudStatus::Success && changes == before) {
            // Sent again next time if it cannot be saved: harmless.
            static_cast<void>(Save(sent));
        }
        return status;
    }
    if (names.empty() || names.front() == name) {
        state.known = true;
        return CloudStatus::Success;
    }
    const auto before = changes;
    lock.unlock();
    for (const auto& candidate : names) {
        std::string text;
        const auto status =
            provider.Get(std::format("settings/{}", candidate), MaxLimitsSize, &text);
        if (status == CloudStatus::Unavailable || status == CloudStatus::Rejected) {
            return status;
        }
        const auto limits = status == CloudStatus::Success ? ParseLimits(text) : std::nullopt;
        if (!limits) {
            // Damaged, or from a later version of the program: the one before still says something.
            continue;
        }
        lock.lock();
        if (changes == before && Save({.name = candidate, .limits = *limits}) != Status::Success) {
            // Applies until the program is closed.
            state = {.limits = *limits, .defined = true, .known = true};
            name = candidate;
        }
        return CloudStatus::Success;
    }
    lock.lock();
    state.known = true;
    return CloudStatus::Success;
}

} // namespace CloudSync
