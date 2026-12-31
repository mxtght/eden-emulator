// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <chrono>
#include <functional>

namespace CloudSync {

/// Measures time on this computer only, sleep included. Never the date, which may be wrong.
using SafetyClock = std::function<std::chrono::milliseconds()>;
[[nodiscard]] std::chrono::milliseconds SafetyNow();

/// What keeps a computer that cleans the cloud from removing files another one counts on, although
/// neither can lock anything.
///
/// Who sends a version relies on files that were in the cloud when it looked, and shows the version
/// before PublishLimit. Who cleans only removes copies that nothing used during RemovalDelay, right
/// after having looked again: by then it sees that version. Past PublishLimit, the sender looks
/// again once every removal decided without seeing the version is over.
namespace Safety {
/// How long what was seen in the cloud can be relied on to start sending a version.
inline constexpr std::chrono::minutes ReuseLimit{1};
/// Between that look and the moment the version is visible. Later, it has to be checked.
inline constexpr std::chrono::minutes PublishLimit{5};
/// After having looked, no removal starts later than this.
inline constexpr std::chrono::minutes SurveyLimit{2};
/// Before checking a version that was visible late. Longer than SurveyLimit.
inline constexpr std::chrono::minutes SettleDelay{4};
/// How long a copy stays useless before it is removed. Longer than PublishLimit.
inline constexpr std::chrono::minutes RemovalDelay{10};
} // namespace Safety

} // namespace CloudSync
