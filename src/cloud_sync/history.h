// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <unordered_map>
#include <vector>

#include "cloud_sync/version.h"

namespace CloudSync {

/// Compares competing versions, even many of them.
///
/// Ancestry alone would see a save recorded separately by several computers as separate progress.
/// A version is also older when another one already went through the same save, knowing at least
/// every save this one went through. Going back to an old save is therefore never older than what
/// it replaced.
class History {
public:
    /// Only the given versions can be compared. Among identical ones, preferred, or else what
    /// replaces it, stands for the others.
    History(const std::vector<Hash>& versions, const VersionLoader& load,
            const std::optional<Hash>& preferred = {});

    [[nodiscard]] bool SameContents(const Hash& id, const Hash& other) const;

    /// Those nothing else replaces, each save once, in the same order on every computer. A version
    /// older than an older one is older too. Two that both went through the other are kept.
    [[nodiscard]] const std::vector<Hash>& Latest() const {
        return latest;
    }
    /// Holds the same save as one of the latest, but knows something it does not: whatever replaces
    /// that one must replace these too.
    [[nodiscard]] const std::vector<Hash>& Twins() const {
        return twins;
    }
    /// Whether other, one of the latest, replaces id. False if each of them went through the other.
    [[nodiscard]] bool IsReplaced(const Hash& id, const Hash& other) const;

private:
    /// One bit per known version.
    using Bits = std::vector<std::uint64_t>;
    using Index = std::size_t;

    struct Node {
        std::vector<Index> parents;
        std::size_t contents{};
        bool readable{};
    };
    struct Compared {
        Index node{};
        Bits past;
        /// Every version that holds the same save, and knows at least as much.
        Bits same;
        /// The whole past could be read. Otherwise only ancestry counts.
        bool complete{};
    };

    [[nodiscard]] Bits FindPast(Index start) const;
    /// Every save a version went through, its own included.
    [[nodiscard]] Bits FindKnown(Index start, const Bits& past) const;
    [[nodiscard]] bool IsCovered(const Compared& mine, const Compared& theirs) const;
    [[nodiscard]] const Compared& Get(const Hash& id) const;

    std::unordered_map<Hash, Index> indices;
    std::vector<Node> nodes;
    std::size_t contents_count{};
    std::unordered_map<Index, Compared> compared;
    /// Competing versions, and which of them each one leads to.
    std::vector<Index> competing;
    std::vector<Bits> newer;
    std::vector<Hash> latest;
    std::vector<Hash> twins;
};

} // namespace CloudSync
