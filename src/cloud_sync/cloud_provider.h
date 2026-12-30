// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace CloudSync {

enum class CloudStatus {
    Success,
    NotFound,
    /// Network or service trouble. Worth trying again later.
    Unavailable,
    /// Credentials or quota: trying again is useless until the user does something.
    Rejected,
};

/// A storage service. Changing service only takes another implementation.
///
/// Names look like paths: '/'-separated components made of lowercase letters, digits, '-' and '.'.
/// Objects are immutable and there is deliberately no way to delete or replace one: no bug here can
/// destroy remote versions.
/// Implementations must be thread safe and give up after a reasonable time.
class CloudProvider {
public:
    virtual ~CloudProvider() = default;

    /// Success means that the service has safely stored the whole object. Storing the same object
    /// again must succeed.
    [[nodiscard]] virtual CloudStatus Put(std::string_view name, std::string_view data) = 0;

    /// Objects larger than max_size are refused.
    [[nodiscard]] virtual CloudStatus Get(std::string_view name, std::uint64_t max_size,
                                          std::string* out_data) = 0;

    /// Lists the names directly inside a directory, such as "saves/<save key>". A directory nothing
    /// was ever stored in is empty, not an error.
    [[nodiscard]] virtual CloudStatus List(std::string_view directory,
                                           std::vector<std::string>* out_names) = 0;
};

} // namespace CloudSync
