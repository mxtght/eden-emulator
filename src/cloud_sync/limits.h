// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace CloudSync {

/// As cloud services count: 1 GB is 1000 MB.
inline constexpr std::uint64_t Megabyte = 1'000'000;
inline constexpr std::uint64_t Gigabyte = 1000 * Megabyte;
inline constexpr std::uint64_t Terabyte = 1000 * Gigabyte;

/// Choices of the user shared by every computer that uses the same Eden folder. Each computer
/// having its own would make one remove what another one keeps.
struct Limits {
    static constexpr std::uint32_t MaxKeep = 1000;
    static constexpr std::uint64_t MaxQuota = 1000 * Terabyte;

    /// Versions kept for each save.
    std::uint32_t keep{10};
    bool quota_enabled{};
    std::uint64_t quota{10 * Gigabyte};
    bool reminder_enabled{true};
    /// Part of the quota from which the user is reminded of it.
    std::uint32_t reminder_percent{80};
    /// Stops sending once the quota is exceeded.
    bool block_uploads{true};

    bool operator==(const Limits&) const = default;
};

/// What to apply when someone went from one choice to another while the current one may have
/// changed elsewhere: only what they changed. The settings of the quota go together.
[[nodiscard]] Limits Merge(const Limits& from, const Limits& to, const Limits& current);

enum class QuotaLevel { Normal, Reminder, Exceeded };

[[nodiscard]] QuotaLevel GetQuotaLevel(const Limits& limits, std::uint64_t used);
/// Rounded down: a quota is not said to be reached before it is.
[[nodiscard]] std::uint64_t GetQuotaPercent(const Limits& limits, std::uint64_t used);

[[nodiscard]] std::string Serialize(const Limits& limits);
/// Refuses values out of range.
[[nodiscard]] std::optional<Limits> ParseLimits(std::string_view text);

/// Objects are never replaced: each change gets a higher number. The device tells apart two changes
/// made at the same time.
[[nodiscard]] std::string LimitsName(std::uint32_t number, std::string_view device);
/// Empty when this is not the name of such an object.
[[nodiscard]] std::optional<std::uint32_t> ReadLimitsName(std::string_view name);

} // namespace CloudSync
