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
constexpr std::uint64_t MaxFileSize = 65536;
/// Far more than anyone changes their mind while a single object is sent.
constexpr std::size_t MaxAttempts = 32;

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
// replaces when it was not sent yet, and three lines for each attempt to send it.
void SharedLimits::Load() {
    const auto text = ReadSmallFile(file, MaxFileSize);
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
        while (!rest.empty()) {
            std::string attempt{TakeLine(rest)};
            const auto chosen = ParseLimits(TakeLine(rest));
            const auto sent = ParseLimits(TakeLine(rest));
            if (!ReadLimitsName(attempt) || !chosen || !sent) {
                break;
            }
            attempts.push_back({.name = std::move(attempt), .chosen = *chosen, .sent = *sent});
        }
    }
    name = stored_name;
    state = {.limits = *limits, .defined = true, .known = true};
}

Status SharedLimits::Save(const Stored& stored) {
    auto text = std::format("{}\n{}\n{}", cloud_folder, stored.name, Serialize(stored.limits));
    if (stored.name.empty()) {
        text += std::format("{}\n{}", stored.base_name, Serialize(stored.base));
        for (const auto& attempt : stored.attempts) {
            text += std::format("{}\n{}{}", attempt.name, Serialize(attempt.chosen),
                                Serialize(attempt.sent));
        }
    }
    const auto status = WriteFileAtomic(file, text);
    if (status == Status::Success) {
        Apply(stored);
        unsaved = false;
    }
    failing = status != Status::Success;
    return status;
}

void SharedLimits::Apply(const Stored& stored) {
    name = stored.name;
    base_name = stored.base_name;
    base = stored.base;
    attempts = stored.attempts;
    state = {.limits = stored.limits, .defined = true, .known = true};
}

void SharedLimits::SaveFromCloud(const Stored& stored) {
    if (Save(stored) != Status::Success) {
        Apply(stored);
        unsaved = true;
    }
}

SharedLimitsState SharedLimits::Get() const {
    std::scoped_lock lock{mutex};
    auto result = state;
    result.unsaved = failing;
    return result;
}

Status SharedLimits::SetLocked(const Limits& limits) {
    if (!ParseLimits(Serialize(limits))) {
        return Status::Corrupted;
    }
    const bool unsent = state.defined && name.empty();
    const auto unreadable = state.unreadable;
    const bool was_failing = failing;
    const auto status = Save({.name = {},
                              .limits = limits,
                              .base_name = unsent ? base_name : name,
                              .base = unsent ? base : state.limits,
                              .attempts = attempts});
    if (status == Status::Success) {
        // Until it is sent.
        state.unreadable = unreadable;
        ++changes;
    } else {
        // Refused as a whole: nothing waits because of it.
        failing = was_failing;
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

bool SharedLimits::IsSettled() const {
    std::scoped_lock lock{mutex};
    return !unsaved && (!state.defined || !name.empty() || state.unreadable);
}

CloudStatus SharedLimits::Send(CloudProvider& provider, const std::vector<std::string>& names,
                               std::unique_lock<std::mutex>& lock) {
    const auto latest = names.empty() ? std::string{} : std::ranges::max(names);
    Stored chosen{.name = name,
                  .limits = state.limits,
                  .base_name = base_name,
                  .base = base,
                  .attempts = attempts};
    const auto before = changes;
    Stored sent{.name = {}, .limits = chosen.limits, .base_name = {}, .base = {}, .attempts = {}};
    for (const auto& attempt : chosen.attempts) {
        if (std::ranges::contains(names, attempt.name)) {
            // It did arrive, and others may have built on it: only what was changed here since then
            // is still to be sent.
            chosen.base = attempt.chosen;
        }
    }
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
                // Otherwise it stays to be sent: the file still says so.
                static_cast<void>(Save(sent));
                return CloudStatus::Success;
            }
        }
    }
    // Above what this computer knows too: the service may not show it any more.
    auto known = std::max({latest, chosen.name, chosen.base_name});
    const bool again = !chosen.attempts.empty() && chosen.attempts.back().name > known &&
                       chosen.attempts.back().chosen == chosen.limits &&
                       chosen.attempts.back().sent == sent.limits;
    for (const auto& attempt : chosen.attempts) {
        // It may still arrive, and must not replace a later choice.
        known = std::max(known, attempt.name);
    }
    const auto highest = ReadLimitsName(known).value_or(0);
    if (!again && highest == std::numeric_limits<std::uint32_t>::max()) {
        // Only a forged name goes that far. It must not stop the saves from being sent.
        state.unreadable = true;
        return CloudStatus::Success;
    }
    sent.name = again ? chosen.attempts.back().name : LimitsName(highest + 1, device);
    if (chosen.name.empty() && !again) {
        // Before it leaves: the answer may be lost, or the program closed.
        const auto unreadable = state.unreadable;
        auto waiting = chosen;
        waiting.base = base;
        if (waiting.attempts.size() >= MaxAttempts) {
            waiting.attempts.erase(waiting.attempts.begin());
        }
        waiting.attempts.push_back(
            {.name = sent.name, .chosen = chosen.limits, .sent = sent.limits});
        if (Save(waiting) != Status::Success) {
            // Sent without a trace, it would come back as a new choice once the program restarts.
            return CloudStatus::Success;
        }
        state.unreadable = unreadable;
    }
    lock.unlock();
    const auto status = provider.Put(std::format("settings/{}", sent.name), Serialize(sent.limits));
    lock.lock();
    if (status == CloudStatus::Success && changes == before) {
        SaveFromCloud(sent);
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
    if (unsaved) {
        const auto unreadable = state.unreadable;
        static_cast<void>(Save({.name = name,
                                .limits = state.limits,
                                .base_name = base_name,
                                .base = base,
                                .attempts = attempts}));
        state.unreadable = unreadable;
    }
    // Also when the service lost the latest choice: an earlier one could remove what must be kept.
    if (state.defined && (name.empty() || latest < name)) {
        return Send(provider, names, lock);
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
    SaveFromCloud(
        {.name = latest, .limits = *result.limits, .base_name = {}, .base = {}, .attempts = {}});
    return CloudStatus::Success;
}

} // namespace CloudSync
