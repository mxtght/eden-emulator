// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "cloud_sync/version.h"

namespace CloudSync {

/// How a few versions descend from each other, even through versions that are not among them.
class Ancestry {
public:
    /// load may know more versions than those given. One it cannot read is taken for a first one.
    Ancestry(const std::vector<Hash>& versions, const VersionLoader& load);

    /// Those no other one descends from: the current one, or the sides of a conflict.
    [[nodiscard]] std::vector<Hash> Heads() const;

    /// Which of the versions this one descends from, even through others.
    [[nodiscard]] std::vector<Hash> Past(const Hash& id) const;

    /// What to remove to keep the most recent ones only. A version counts as more recent when it
    /// descends from the other, or when nothing links them and its date is later. Heads are always
    /// kept: a wrong clock can neither remove the current save, nor a side of a conflict.
    [[nodiscard]] std::vector<Hash> Expired(std::size_t keep) const;

    /// Versions something descends from, or is given, that could not be read.
    [[nodiscard]] const std::unordered_set<Hash>& Missing() const {
        return missing;
    }

private:
    struct Entry {
        Hash id;
        std::int64_t created{};
        /// Which of the versions it descends from, one bit for each.
        std::vector<std::uint64_t> past;
    };

    std::vector<Entry> entries;
    std::unordered_set<Hash> missing;
};

/// Descriptions of versions whose files were removed. Comparing computers takes the whole ancestry:
/// it is kept, but in a few objects instead of one for each version.
///
/// Being in a pack is final: such a version is never offered again.
struct Pack {
    /// Serialized versions.
    std::unordered_map<Hash, std::string> versions;
};

/// Well under what can be read back.
constexpr std::size_t MaxPackSize = 8 * 1024 * 1024;

/// The same versions always give the same text.
[[nodiscard]] std::string Serialize(const Pack& pack);

/// Refuses a pack with anything but intact versions of this save.
[[nodiscard]] std::optional<Pack> ParsePack(std::string_view save_key, std::string_view text);

/// As few packs as their size allows.
[[nodiscard]] std::vector<Pack> SplitIntoPacks(std::unordered_map<Hash, std::string> versions);

/// Name of a pack next to the versions of its save, and back to its hash.
[[nodiscard]] std::string PackName(const Hash& hash);
[[nodiscard]] std::optional<Hash> ReadPackName(std::string_view name);

} // namespace CloudSync
