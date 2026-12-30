// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <functional>
#include <iterator>
#include <optional>
#include <ranges>
#include <utility>

#include "cloud_sync/file_util.h"
#include "cloud_sync/history.h"

namespace CloudSync {

namespace {

using Bits = std::vector<std::uint64_t>;

Bits MakeBits(std::size_t count) {
    return Bits((count + 63) / 64);
}

bool Test(const Bits& bits, std::size_t index) {
    return (bits[index / 64] >> (index % 64) & 1) != 0;
}

void Set(Bits& bits, std::size_t index) {
    bits[index / 64] |= std::uint64_t{1} << (index % 64);
}

bool Intersect(const Bits& a, const Bits& b) {
    return std::ranges::any_of(std::views::iota(std::size_t{0}, a.size()),
                               [&](std::size_t i) { return (a[i] & b[i]) != 0; });
}

/// What a version holds, whoever recorded it and when.
std::optional<Hash> HashContents(const Version& version) {
    return HashBytes(Serialize({.save_key = version.save_key, .contents = version.contents}));
}

} // Anonymous namespace

History::History(const std::vector<Hash>& versions, const VersionLoader& load) {
    std::vector<const Hash*> names;
    const auto add = [&](const Hash& id) {
        const auto [it, added] = indices.try_emplace(id, nodes.size());
        if (added) {
            nodes.emplace_back();
            names.push_back(&it->first);
        }
        return it->second;
    };
    for (const auto& id : versions) {
        add(id);
    }
    std::unordered_map<Hash, std::size_t> known_contents;
    for (Index i = 0; i < nodes.size(); ++i) {
        const auto version = load(*names[i]);
        const auto contents = version ? HashContents(*version) : std::nullopt;
        if (!contents) {
            continue;
        }
        nodes[i].contents =
            known_contents.try_emplace(*contents, known_contents.size()).first->second;
        nodes[i].readable = true;
        nodes[i].deliberate =
            version->origin == Origin::Restore || version->origin == Origin::Merge;
        for (const auto& parent : version->parents) {
            const auto index = add(parent);
            nodes[i].parents.push_back(index);
            nodes[index].children.push_back(i);
        }
    }

    std::vector<std::vector<Index>> holders(known_contents.size());
    for (Index i = 0; i < nodes.size(); ++i) {
        if (nodes[i].readable) {
            holders[nodes[i].contents].push_back(i);
        }
    }
    auto replaced = MakeBits(nodes.size());
    for (const auto& id : versions) {
        const auto index = indices.at(id);
        if (compared.contains(index)) {
            continue;
        }
        Compared one{
            .node = index, .past = Walk(index, &Node::parents), .same = MakeBits(nodes.size())};
        const auto& node = nodes[index];
        if (node.readable) {
            for (const auto holder : holders[node.contents]) {
                Set(one.same, holder);
            }
        }
        if (node.deliberate) {
            for (const auto parent : node.parents) {
                const auto after = Walk(parent, &Node::children);
                std::ranges::transform(one.same, after, one.same.begin(), std::bit_and{});
            }
        }
        std::ranges::transform(replaced, one.past, replaced.begin(), std::bit_or{});
        compared.emplace(index, std::move(one));
    }

    // Every computer goes through them in the same order: among identical ones
    // the first stands for the others, and a choice of the user goes first.
    for (const auto& [index, one] : compared) {
        if (!Test(replaced, index)) {
            competing.push_back(index);
        }
    }
    std::ranges::sort(competing, {}, [&](Index index) {
        return std::pair<bool, const Hash&>{!nodes[index].deliberate, *names[index]};
    });
    const auto count = competing.size();
    std::vector<const Compared*> list;
    for (const auto index : competing) {
        list.push_back(&compared.at(index));
        newer.push_back(MakeBits(count));
    }
    for (std::size_t i = 0; i < count; ++i) {
        for (std::size_t j = 0; j < count; ++j) {
            if (IsCovered(*list[i], *list[j])) {
                Set(newer[i], j);
            }
        }
    }
    // Step by step.
    for (std::size_t middle = 0; middle < count; ++middle) {
        for (std::size_t i = 0; i < count; ++i) {
            if (i != middle && Test(newer[i], middle)) {
                std::ranges::transform(newer[i], newer[middle], newer[i].begin(), std::bit_or{});
            }
        }
    }
    auto listed = MakeBits(known_contents.size());
    for (std::size_t i = 0; i < count; ++i) {
        const auto& node = nodes[competing[i]];
        const bool is_replaced =
            std::ranges::any_of(std::views::iota(std::size_t{0}, count), [&](std::size_t j) {
                return Test(newer[i], j) && !Test(newer[j], i);
            });
        if (is_replaced || (node.readable && Test(listed, node.contents))) {
            continue;
        }
        if (node.readable) {
            Set(listed, node.contents);
        }
        latest.push_back(*names[competing[i]]);
    }
}

History::Bits History::Walk(Index start, std::vector<Index> Node::* next) const {
    auto found = MakeBits(nodes.size());
    std::vector<Index> pending{start};
    while (!pending.empty()) {
        const auto& node = nodes[pending.back()];
        pending.pop_back();
        for (const auto index : node.*next) {
            if (!Test(found, index)) {
                Set(found, index);
                pending.push_back(index);
            }
        }
    }
    return found;
}

bool History::IsOlder(const Compared& mine, const Compared& theirs) const {
    return Test(theirs.past, mine.node) || Intersect(mine.same, theirs.past);
}

bool History::IsCovered(const Compared& mine, const Compared& theirs) const {
    const auto& a = nodes[mine.node];
    const auto& b = nodes[theirs.node];
    if (mine.node == theirs.node || (a.readable && b.readable && a.contents == b.contents)) {
        return true;
    }
    return IsOlder(mine, theirs) && (Test(theirs.past, mine.node) || !IsOlder(theirs, mine));
}

const History::Compared& History::Get(const Hash& id) const {
    return compared.at(indices.at(id));
}

bool History::Descends(const Hash& other, const Hash& id) const {
    return Test(Get(other).past, Get(id).node);
}

bool History::SameContents(const Hash& id, const Hash& other) const {
    const auto& a = nodes[Get(id).node];
    const auto& b = nodes[Get(other).node];
    return a.readable && b.readable && a.contents == b.contents;
}

bool History::IsReplaced(const Hash& id, const Hash& other) const {
    const auto& mine = Get(id);
    const auto position = [this](Index node) {
        return static_cast<std::size_t>(
            std::distance(competing.begin(), std::ranges::find(competing, node)));
    };
    const auto goal = position(Get(other).node);
    const auto start = position(mine.node);
    for (std::size_t i = 0; i < competing.size(); ++i) {
        if (IsCovered(mine, compared.at(competing[i])) && Test(newer[i], goal)) {
            return start == competing.size() || !Test(newer[goal], start);
        }
    }
    return false;
}

} // namespace CloudSync
