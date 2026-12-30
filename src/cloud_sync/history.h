// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstddef>
#include <cstdint>
#include <unordered_map>
#include <vector>

#include "cloud_sync/version.h"

namespace CloudSync {

/// Compares competing versions, even many of them: each past is only gone
/// through once.
///
/// Ancestry alone would see a save recorded separately by several computers as
/// separate progress. Contents are compared too: a version is also older when
/// another one already went through the same save. Going back on purpose is
/// progress: it is only older than the same choice, made knowing as much.
class History {
public:
    /// Only the given versions can be compared.
    History(const std::vector<Hash>& versions, const VersionLoader& load);

    /// Whether other descends from id.
    [[nodiscard]] bool Descends(const Hash& other, const Hash& id) const;
    [[nodiscard]] bool SameContents(const Hash& id, const Hash& other) const;

    /// Those nothing else replaces, each save once, in the same order on every
    /// computer. A version older than an older one is older too. Two that both
    /// went through the other are kept.
    [[nodiscard]] const std::vector<Hash>& Latest() const {
        return latest;
    }
    /// Whether other, one of the latest, replaces id. False if each of them went
    /// through the other.
    [[nodiscard]] bool IsReplaced(const Hash& id, const Hash& other) const;

private:
    /// One bit per known version.
    using Bits = std::vector<std::uint64_t>;
    using Index = std::size_t;

    struct Node {
        std::vector<Index> parents;
        std::vector<Index> children;
        std::size_t contents{};
        bool readable{};
        bool deliberate{};
    };
    struct Compared {
        Index node{};
        Bits past;
        /// Where the same save makes this one older.
        Bits same;
    };

    [[nodiscard]] Bits Walk(Index start, std::vector<Index> Node::* next) const;
    [[nodiscard]] bool IsOlder(const Compared& mine, const Compared& theirs) const;
    [[nodiscard]] bool IsCovered(const Compared& mine, const Compared& theirs) const;
    [[nodiscard]] const Compared& Get(const Hash& id) const;

    std::unordered_map<Hash, Index> indices;
    std::vector<Node> nodes;
    std::unordered_map<Index, Compared> compared;
    /// Competing versions, and which of them each one leads to.
    std::vector<Index> competing;
    std::vector<Bits> newer;
    std::vector<Hash> latest;
};

} // namespace CloudSync
