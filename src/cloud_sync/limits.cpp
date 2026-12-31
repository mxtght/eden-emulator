// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <charconv>
#include <format>

#include "cloud_sync/json.h"
#include "cloud_sync/limits.h"

namespace CloudSync {

namespace {

constexpr std::size_t NumberSize = 10;

} // Anonymous namespace

Limits Merge(const Limits& from, const Limits& to, const Limits& current) {
    auto quota_only = to;
    quota_only.keep = from.keep;
    auto merged = quota_only == from ? current : to;
    merged.keep = to.keep == from.keep ? current.keep : to.keep;
    return merged;
}

QuotaLevel GetQuotaLevel(const Limits& limits, std::uint64_t used) {
    if (!limits.quota_enabled) {
        return QuotaLevel::Normal;
    }
    if (used > limits.quota) {
        return QuotaLevel::Exceeded;
    }
    return limits.reminder_enabled && GetQuotaPercent(limits, used) >= limits.reminder_percent
               ? QuotaLevel::Reminder
               : QuotaLevel::Normal;
}

std::uint64_t GetQuotaPercent(const Limits& limits, std::uint64_t used) {
    // In two steps: used may be too large to be multiplied.
    return used / limits.quota * 100 + used % limits.quota * 100 / limits.quota;
}

std::string Serialize(const Limits& limits) {
    return std::format("{{\"version\":1,\"keep\":{},\"quota_enabled\":{},\"quota\":{},"
                       "\"reminder_enabled\":{},\"reminder_percent\":{},\"block_uploads\":{}}}\n",
                       limits.keep, limits.quota_enabled, limits.quota, limits.reminder_enabled,
                       limits.reminder_percent, limits.block_uploads);
}

std::optional<Limits> ParseLimits(std::string_view text) {
    const JsonDocument json{text};
    const auto root = json.Root();
    const auto keep = root["keep"].Unsigned();
    const auto quota_enabled = root["quota_enabled"].Bool();
    const auto quota = root["quota"].Unsigned();
    const auto reminder_enabled = root["reminder_enabled"].Bool();
    const auto reminder_percent = root["reminder_percent"].Unsigned();
    const auto block_uploads = root["block_uploads"].Bool();
    if (root["version"].Unsigned() != 1 || !keep || !quota_enabled || !quota || !reminder_enabled ||
        !reminder_percent || !block_uploads || *keep == 0 || *keep > Limits::MaxKeep ||
        *quota == 0 || *quota > Limits::MaxQuota || *reminder_percent == 0 ||
        *reminder_percent > 100) {
        return std::nullopt;
    }
    return Limits{.keep = static_cast<std::uint32_t>(*keep),
                  .quota_enabled = *quota_enabled,
                  .quota = *quota,
                  .reminder_enabled = *reminder_enabled,
                  .reminder_percent = static_cast<std::uint32_t>(*reminder_percent),
                  .block_uploads = *block_uploads};
}

std::string LimitsName(std::uint32_t number, std::string_view device) {
    return std::format("{:010}-{}", number, device);
}

std::optional<std::uint32_t> ReadLimitsName(std::string_view name) {
    if (name.size() <= NumberSize + 1 || name[NumberSize] != '-') {
        return std::nullopt;
    }
    std::uint32_t number{};
    const auto [end, error] = std::from_chars(name.data(), name.data() + NumberSize, number);
    return error == std::errc{} && end == name.data() + NumberSize ? std::optional{number}
                                                                   : std::nullopt;
}

} // namespace CloudSync
