// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <chrono>
#include <cstddef>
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

struct CloudObject {
    /// Inside the directory it was listed in.
    std::string name;
    /// Identifies this very copy for the service. Storing the object again makes another one.
    std::string copy;
    /// What it takes on the service.
    std::uint64_t size{};
};

/// A storage service. Changing service only takes another implementation.
///
/// Names look like paths: '/'-separated components made of lowercase letters, digits, '-' and '.'.
/// Objects are immutable. They are only removed by CloudCleaner, one listed copy at a time: a
/// computer that stores the same object again meanwhile cannot lose it.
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

    /// Same as Put, but always makes a new copy: those listed before may be about to be removed.
    [[nodiscard]] virtual CloudStatus Renew(std::string_view name, std::string_view data) = 0;

    /// Same as List, with every copy of each object, the most recent one first.
    [[nodiscard]] virtual CloudStatus ListObjects(std::string_view directory,
                                                  std::vector<CloudObject>* out_objects) = 0;

    /// Same, inside each of these directories of directory, in the same order. out_others counts
    /// the other directories that hold something. Much cheaper than one listing for each with some
    /// services.
    [[nodiscard]] virtual CloudStatus ListInside(std::string_view directory,
                                                 const std::vector<std::string>& names,
                                                 std::vector<std::vector<CloudObject>>* out_objects,
                                                 std::size_t* out_others) = 0;

    /// Removes one copy, and never a newer one. Success when it is already gone.
    [[nodiscard]] virtual CloudStatus Remove(const CloudObject& object) = 0;

    /// What the whole folder takes on the service, all computers and all saves together.
    [[nodiscard]] virtual CloudStatus MeasureUsage(std::uint64_t* out_size) = 0;

    /// How long a change may take to show in MeasureUsage.
    [[nodiscard]] virtual std::chrono::milliseconds MeasureDelay() const {
        return {};
    }
};

} // namespace CloudSync
