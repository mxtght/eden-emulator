// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <format>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "cloud_sync/file_util.h"
#include "cloud_sync/shared_limits.h"

namespace CloudSync {

namespace {

constexpr std::uint64_t MaxLimitsSize = 4096;

std::string_view TakeLine(std::string_view& text) {
    const auto end = text.find('\n');
    const auto line = text.substr(0, end);
    text.remove_prefix(end == std::string_view::npos ? text.size() : end + 1);
    return line;
}

struct ReadResult {
    CloudStatus cloud{CloudStatus::Success};
    /// Empty when the object is damaged, or from a later version of the program.
    std::optional<Limits> limits;
};

ReadResult ReadFrom(CloudProvider& provider, const std::string& name) {
    std::string text;
    const auto status = provider.Get(std::format("settings/{}", name), MaxLimitsSize, &text);
    if (status == CloudStatus::Unavailable || status == CloudStatus::Rejected) {
        return {.cloud = status, .limits = {}};
    }
    return {.limits = status == CloudStatus::Success ? ParseLimits(text) : std::nullopt};
}

} // Anonymous namespace

SharedLimits::SharedLimits(std::filesystem::path file_, std::string cloud_folder_,
                           std::string device_)
    : file{std::move(file_)}, cloud_folder{std::move(cloud_folder_)}, device{std::move(device_)} {
    Load();
}

// A line for each: the folder, the name of the object, the same text as in the cloud, then what it
// replaces when it was not sent yet.
void SharedLimits::Load() {
    const auto text = ReadSmallFile(file, MaxLimitsSize);
    if (!text) {
        return;
    }
    std::string_view rest{*text};
    const bool same_folder = TakeLine(rest) == cloud_folder;
    const std::string stored_name{TakeLine(rest)};
    const auto limits = ParseLimits(TakeLine(rest));
    if (!limits) {
        return;
    }
    if (!same_folder) {
        // Until someone chooses for this folder: the versions kept so far must not go away.
        state.limits.keep = limits->keep;
        return;
    }
    if (stored_name.empty()) {
        base_name = TakeLine(rest);
        base = ParseLimits(TakeLine(rest)).value_or(Limits{});
    }
    name = stored_name;
    state = {.limits = *limits, .defined = true, .known = true};
}

Status SharedLimits::Save(const Stored& stored) {
    auto text = std::format("{}\n{}\n{}", cloud_folder, stored.name, Serialize(stored.limits));
    if (stored.name.empty()) {
        text += std::format("{}\n{}", stored.base_name, Serialize(stored.base));
    }
    const auto status = WriteFileAtomic(file, text);
    if (status == Status::Success) {
        name = stored.name;
        base_name = stored.base_name;
        base = stored.base;
        state = {.limits = stored.limits, .defined = true, .known = true};
    }
    return status;
}

SharedLimitsState SharedLimits::Get() const {
    std::scoped_lock lock{mutex};
    return state;
}

Status SharedLimits::SetLocked(const Limits& limits) {
    if (!ParseLimits(Serialize(limits))) {
        return Status::Corrupted;
    }
    const bool unsent = state.defined && name.empty();
    const auto unreadable = state.unreadable;
    const auto status = Save({.name = {},
                              .limits = limits,
                              .base_name = unsent ? base_name : name,
                              .base = unsent ? base : state.limits});
    if (status == Status::Success) {
        // Until it is sent.
        state.unreadable = unreadable;
        ++changes;
    }
    return status;
}

Status SharedLimits::Set(const Limits& limits) {
    std::scoped_lock lock{mutex};
    return SetLocked(limits);
}

Status SharedLimits::Change(const Limits& from, const Limits& to) {
    std::scoped_lock lock{mutex};
    const auto merged = Merge(from, to, state.limits);
    if (state.defined && !state.unreadable && merged == state.limits) {
        return Status::Success;
    }
    return SetLocked(merged);
}

bool SharedLimits::HasUnsent() const {
    std::scoped_lock lock{mutex};
    return state.defined && name.empty();
}

CloudStatus SharedLimits::Send(CloudProvider& provider, const std::string& latest,
                               std::unique_lock<std::mutex>& lock) {
    const Stored chosen{.name = name, .limits = state.limits, .base_name = base_name, .base = base};
    const auto before = changes;
    Stored sent{.name = {}, .limits = chosen.limits, .base_name = {}, .base = {}};
    if (chosen.name.empty() && !latest.empty() && latest > chosen.base_name) {
        // Another computer made a choice since: what was not changed here is kept.
        lock.unlock();
        const auto other = ReadFrom(provider, latest);
        lock.lock();
        if (other.cloud != CloudStatus::Success) {
            return other.cloud;
        }
        if (changes != before) {
            return CloudStatus::Success;
        }
        if (other.limits) {
            sent.limits = Merge(chosen.base, chosen.limits, *other.limits);
            if (sent.limits == *other.limits) {
                sent.name = latest;
                static_cast<void>(Save(sent));
                return CloudStatus::Success;
            }
        }
    }
    // Above what this computer knows too: the service may not show it any more.
    const auto known = std::max({latest, chosen.name, chosen.base_name});
    const auto highest = ReadLimitsName(known).value_or(0);
    if (highest == std::numeric_limits<std::uint32_t>::max()) {
        // Only a forged name goes that far. It must not stop the saves from being sent.
        state.unreadable = true;
        return CloudStatus::Success;
    }
    sent.name = LimitsName(highest + 1, device);
    lock.unlock();
    const auto status = provider.Put(std::format("settings/{}", sent.name), Serialize(sent.limits));
    lock.lock();
    if (status == CloudStatus::Success && changes == before) {
        // Sent again next time if it cannot be saved: harmless.
        static_cast<void>(Save(sent));
    }
    return status;
}

CloudStatus SharedLimits::Synchronize(CloudProvider& provider) {
    std::vector<std::string> names;
    if (const auto status = provider.List("settings", &names); status != CloudStatus::Success) {
        return status;
    }
    std::erase_if(names, [](const std::string& entry) { return !ReadLimitsName(entry); });
    // The highest number. The same one twice comes from two changes at the same time: every
    // computer must pick the same.
    const auto latest = names.empty() ? std::string{} : std::ranges::max(names);

    std::unique_lock lock{mutex};
    // Also when the service lost the latest choice: an earlier one could remove what must be kept.
    if (state.defined && (name.empty() || latest < name)) {
        return Send(provider, latest, lock);
    }
    if (latest == name) {
        state.known = true;
        state.unreadable = false;
        return CloudStatus::Success;
    }
    const auto before = changes;
    lock.unlock();
    const auto result = ReadFrom(provider, latest);
    lock.lock();
    if (result.cloud != CloudStatus::Success || changes != before) {
        return result.cloud;
    }
    if (!result.limits) {
        // The one before may keep fewer versions.
        state.unreadable = true;
        return CloudStatus::Success;
    }
    if (Save({.name = latest, .limits = *result.limits, .base_name = {}, .base = {}}) !=
        Status::Success) {
        // Applies until the program is closed.
        state = {.limits = *result.limits, .defined = true, .known = true};
        name = latest;
    }
    return CloudStatus::Success;
}

} // namespace CloudSync
